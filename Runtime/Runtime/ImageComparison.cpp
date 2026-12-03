#include "Runtime/ImageComparison.h"

#include <format>
#include <fstream>

#include <nlohmann/json.hpp>

#include "Asset/ImageFile.h"
#include "Asset/ImageManifest.h"
#include "Core/ImageCompare.h"
#include "Core/Log.h"
#include "Core/TerminateHandler.h"
#include "Runtime/ExitCodes.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::string_view MEAN_TOLERANCE_NAME = "image_test.mean_absolute_error";
        constexpr std::string_view MAX_TOLERANCE_NAME = "image_test.max_error";

        // tolerances.json の値は、"unit" が "1/255" なら 255 分の 1 を単位にした数。0〜1 の誤差に直して返す。
        Result<double, std::string> ReadTolerance(const nlohmann::json& json, std::string_view name)
        {
            const auto found = json.find(name);
            if (found == json.end())
            {
                return std::unexpected(std::format("許容値 {} が tolerances.json に無い", name));
            }
            const double value = found->at("value").get<double>();
            const std::string unit = found->at("unit").get<std::string>();
            if (unit != "1/255")
            {
                return std::unexpected(std::format("許容値 {} の単位 {} は、画像の誤差に使えない", name, unit));
            }
            return value / 255.0;
        }

        Asset::ImageManifestEntry MakeCurrentEntry(std::string_view gpu_name, std::string_view driver_version)
        {
            return {
                .approved = false, .gpu_name = std::string(gpu_name), .driver_version = std::string(driver_version)};
        }
    }

    Result<ImageTolerance, std::string> LoadImageTolerance(const std::filesystem::path& path)
    {
        // JSON の例外は、ファイルを読む関数の中で捕まえて Result に変える（rapidyaml の例外を .meta
        // を読む関数の中で捕まえるのと同じ扱い）。
        try
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
            {
                return std::unexpected(std::format("許容値のファイルを開けない: {}", path.string()));
            }
            const auto json = nlohmann::json::parse(stream);
            const auto mean = ReadTolerance(json, MEAN_TOLERANCE_NAME);
            if (!mean)
            {
                return std::unexpected(mean.error());
            }
            const auto max = ReadTolerance(json, MAX_TOLERANCE_NAME);
            if (!max)
            {
                return std::unexpected(max.error());
            }
            return ImageTolerance{.mean_absolute_error = *mean, .max_error = *max};
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            return std::unexpected(std::format("許容値のファイルを読めない: {}: {}", path.string(),
                                               DescribeException(std::current_exception())));
        }
    }

    Result<double, std::string> LoadFlipTolerance(const std::filesystem::path& path, std::string_view name)
    {
        try
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
            {
                return std::unexpected(std::format("許容値のファイルを開けない: {}", path.string()));
            }
            const auto json = nlohmann::json::parse(stream);
            const auto found = json.find(name);
            if (found == json.end())
            {
                return std::unexpected(std::format("許容値 {} が tolerances.json に無い", name));
            }
            if (const std::string unit = found->at("unit").get<std::string>(); unit != "FLIP")
            {
                return std::unexpected(std::format("許容値 {} の単位 {} は、FLIP の平均に使えない", name, unit));
            }
            return found->at("value").get<double>();
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            return std::unexpected(std::format("許容値のファイルを読めない: {}: {}", path.string(),
                                               DescribeException(std::current_exception())));
        }
    }

    int32_t CompareWithCandidate(const TestSceneImage& image, const std::filesystem::path& candidate,
                                 std::string_view gpu_name, std::string_view driver_version,
                                 uint32_t debug_message_count)
    {
        const std::string name = candidate.stem().string();
        const auto directory = candidate.parent_path();
        const auto manifest_path = directory / "manifest.json";
        const auto tolerance = LoadImageTolerance(directory.parent_path() / "tolerances.json");
        if (!tolerance)
        {
            LogError(tolerance.error());
            return ExitCode::BAD_ARGUMENTS;
        }
        auto manifest = Asset::ImageManifest::Load(manifest_path);
        if (!manifest)
        {
            LogError(std::format("マニフェストを読めない: {}", manifest_path.string()));
            return ExitCode::BAD_ARGUMENTS;
        }

        if (!std::filesystem::exists(candidate))
        {
            // 候補が無いときは、今の描画を候補にして承認待ちにする。承認はあとでまとめて利用者が行う。
            std::error_code error;
            std::filesystem::create_directories(directory, error);
            const auto saved = Asset::SaveImagePng(candidate, image.pixels, image.width, image.height);
            if (!saved)
            {
                LogError(std::format("候補を書けない: {}: 0x{:08X}", candidate.string(),
                                     static_cast<uint32_t>(saved.error())));
                return ExitCode::BAD_ARGUMENTS;
            }
            // 引数とシーンと RT を使う印は、マニフェストにある項目のものを残す。
            auto new_entry = MakeCurrentEntry(gpu_name, driver_version);
            if (const auto old_entry = manifest->Find(name))
            {
                new_entry.args = old_entry->args;
                new_entry.scene = old_entry->scene;
                new_entry.requires_raytracing = old_entry->requires_raytracing;
            }
            manifest->Set(name, std::move(new_entry));
            if (!manifest->Save(manifest_path))
            {
                return ExitCode::BAD_ARGUMENTS;
            }
            LogInfo(std::format(
                "compare: scene={} result=NEW-CANDIDATE（候補が無かったので、描いた画像を承認待ちで書いた）", name));
            return debug_message_count == 0 ? ExitCode::GOLDEN_STALE : ExitCode::FAIL;
        }

        const auto loaded = Asset::LoadImagePng(candidate);
        if (!loaded)
        {
            LogError(
                std::format("候補を読めない: {}: 0x{:08X}", candidate.string(), static_cast<uint32_t>(loaded.error())));
            return ExitCode::BAD_ARGUMENTS;
        }

        const auto entry = manifest->Find(name);
        bool is_stale = false;
        if (entry)
        {
            is_stale = entry->gpu_name != gpu_name || entry->driver_version != driver_version;
        }
        else
        {
            manifest->Set(name, MakeCurrentEntry(gpu_name, driver_version));
            if (!manifest->Save(manifest_path))
            {
                return ExitCode::BAD_ARGUMENTS;
            }
            LogInfo(std::format("compare: scene={} マニフェストに項目が無かったので、承認待ちで足した", name));
        }

        if (loaded->width != image.width || loaded->height != image.height)
        {
            LogError(std::format("compare: scene={} result=FAIL 画像の大きさが違う（候補 {}x{}、描画 {}x{}）", name,
                                 loaded->width, loaded->height, image.width, image.height));
            return ExitCode::FAIL;
        }

        const auto difference = CompareImages(loaded->pixels, image.pixels, image.width, image.height);
        // FLIP は記録だけ。合否は今までどおり 2 つの許容値で決める。
        const double flip_mean = ComputeFlipMean(loaded->pixels, image.pixels, image.width, image.height);
        const bool within_tolerance = difference.mean_absolute_error <= tolerance->mean_absolute_error &&
                                      difference.max_error <= tolerance->max_error;
        std::string_view result = within_tolerance ? "PASS" : "FAIL";
        int32_t exit_code = within_tolerance ? ExitCode::PASS : ExitCode::FAIL;
        if (debug_message_count != 0)
        {
            result = "FAIL";
            exit_code = ExitCode::FAIL;
        }
        else if (is_stale)
        {
            // GPU かドライバが違うと、誤差は合否にしない。
            result = "GOLDEN-STALE";
            exit_code = ExitCode::GOLDEN_STALE;
        }
        LogInfo(std::format("compare: scene={} mean_absolute_error={:.8f} ({:.4f}/255) max_error={:.8f} ({:.4f}/255) "
                            "flip_mean={:.6f} identical={} debug_layer_messages={} result={}",
                            name, difference.mean_absolute_error, difference.mean_absolute_error * 255.0,
                            difference.max_error, difference.max_error * 255.0, flip_mean, difference.is_identical,
                            debug_message_count, result));
        return exit_code;
    }
}

#include "Runtime/VisualTest.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Asset/ImageFile.h"
#include "Asset/ImageManifest.h"
#include "Core/ImageCompare.h"
#include "Core/ImageRegionStats.h"
#include "Core/Log.h"
#include "Core/TerminateHandler.h"
#include "RenderHardwareInterface/Device.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ImageComparison.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::string_view DEFAULT_RESPONSE_TOLERANCE_NAME = "visual_test.response.relative_change";

        struct Variant
        {
            std::string name;
        };

        // 応答の検査の 1 行。order の順に、領域の値が閾値を超えて増えること。expect が unchanged なら、
        // order の先頭の値から、どの値も閾値を超えて変わらないこと。
        struct Response
        {
            std::string region;
            std::string metric;
            std::vector<std::string> order;
            ImageRect rect;
            float threshold = 0.0f;
            bool is_unchanged = false;
        };

        struct Plan
        {
            std::vector<Variant> variants;
            std::vector<Response> responses;
        };

        struct Shot
        {
            std::string name;
            TestSceneImage image;
            std::string vrt;
            bool is_size_different = false;
            double mean_absolute_error = 0.0;
            double max_error = 0.0;
        };

        std::optional<double> ReadMetric(const RegionStats& stats, std::string_view metric)
        {
            if (metric == "luminance_mean")
            {
                return stats.luminance_mean;
            }
            if (metric == "luminance_variance")
            {
                return stats.luminance_variance;
            }
            if (metric == "red_mean")
            {
                return stats.red_mean;
            }
            if (metric == "green_mean")
            {
                return stats.green_mean;
            }
            if (metric == "blue_mean")
            {
                return stats.blue_mean;
            }
            if (metric == "edge_pixel_count")
            {
                return static_cast<double>(stats.edge_pixel_count);
            }
            return std::nullopt;
        }

        Result<std::string, std::string> ReadTextFile(const std::filesystem::path& path)
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
            {
                return std::unexpected(std::format("ファイルを開けない: {}", path.string()));
            }
            return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        }

        bool WriteTextFile(const std::filesystem::path& path, const std::string& content)
        {
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            std::ofstream stream(path, std::ios::binary | std::ios::trunc);
            stream.write(content.data(), static_cast<std::streamsize>(content.size()));
            stream.flush();
            if (!stream)
            {
                LogError(std::format("ファイルを書けない: {}", path.string()));
                return false;
            }
            return true;
        }

        // 項目の JSON、項目が指す領域の JSON、tolerances.json を読み、判定する組と応答の検査をまとめる。
        Result<Plan, std::string> LoadPlan(const std::filesystem::path& item_path,
                                           const std::filesystem::path& repo_root,
                                           const std::filesystem::path& tolerances_path)
        {
            auto item_text = ReadTextFile(item_path);
            auto tolerances_text = ReadTextFile(tolerances_path);
            for (const auto* text : {&item_text, &tolerances_text})
            {
                if (!*text)
                {
                    return std::unexpected(text->error());
                }
            }
            try
            {
                const auto item = nlohmann::json::parse(*item_text);
                const std::filesystem::path regions_path = repo_root / item.at("regions").get<std::string>();
                const auto regions_text = ReadTextFile(regions_path);
                if (!regions_text)
                {
                    return std::unexpected(regions_text.error());
                }
                const auto regions = nlohmann::json::parse(*regions_text);
                const auto tolerances = nlohmann::json::parse(*tolerances_text);
                // 画像ごとの違いは、画像ごとのシーンのファイルに持つ。値の上書きは、エディタの保存と読み込みを通らない。
                if (item.contains("scene"))
                {
                    return std::unexpected("項目に共通の scene は置けない。variants ごとに scene を持つ");
                }
                Plan plan;
                for (const auto& variant_json : item.at("variants"))
                {
                    if (variant_json.contains("overrides"))
                    {
                        return std::unexpected("variants に overrides は置けない。画像ごとのシーンのファイルに書く");
                    }
                    Variant variant;
                    variant.name = variant_json.at("name").get<std::string>();
                    // 名前は、画像のファイル名になる。
                    if (variant.name.empty() || variant.name.find_first_of("/\\.") != std::string::npos)
                    {
                        return std::unexpected(
                            std::format("variants の name がファイル名に使えない: {}", variant.name));
                    }
                    plan.variants.push_back(std::move(variant));
                }
                for (const auto& response_json : item.at("responses"))
                {
                    Response response;
                    response.region = response_json.at("region").get<std::string>();
                    response.metric = response_json.at("metric").get<std::string>();
                    response.order = response_json.at("order").get<std::vector<std::string>>();
                    if (!ReadMetric(RegionStats{}, response.metric))
                    {
                        return std::unexpected(std::format("responses の metric を知らない: {}", response.metric));
                    }
                    const std::string expect = response_json.value("expect", std::string("increase"));
                    if (expect != "increase" && expect != "unchanged")
                    {
                        return std::unexpected(std::format("responses の expect を知らない: {}", expect));
                    }
                    response.is_unchanged = expect == "unchanged";
                    if (response.order.size() < 2)
                    {
                        return std::unexpected("responses の order には、variants の名前が 2 つ以上要る");
                    }
                    for (const std::string& name : response.order)
                    {
                        if (std::ranges::find(plan.variants, name, &Variant::name) == plan.variants.end())
                        {
                            return std::unexpected(std::format("responses の order の {} が variants に無い", name));
                        }
                    }
                    const auto region = regions.find(response.region);
                    if (region == regions.end())
                    {
                        return std::unexpected(
                            std::format("領域 {} が {} に無い", response.region, regions_path.string()));
                    }
                    response.rect = {.x = region->at("x").get<uint32_t>(),
                                     .y = region->at("y").get<uint32_t>(),
                                     .width = region->at("width").get<uint32_t>(),
                                     .height = region->at("height").get<uint32_t>()};
                    const std::string tolerance_name =
                        response_json.value("tolerance", std::string(DEFAULT_RESPONSE_TOLERANCE_NAME));
                    const auto tolerance = tolerances.find(tolerance_name);
                    if (tolerance == tolerances.end() || tolerance->at("unit").get<std::string>() != "ratio")
                    {
                        return std::unexpected(
                            std::format("許容値 {} が tolerances.json に無いか、単位が ratio でない", tolerance_name));
                    }
                    response.threshold = tolerance->at("value").get<float>();
                    plan.responses.push_back(std::move(response));
                }
                if (plan.variants.empty() || plan.responses.empty())
                {
                    return std::unexpected("項目には、variants と responses が 1 つ以上要る");
                }
                return plan;
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                return std::unexpected(std::format("項目を読めない: {}: {}", item_path.string(),
                                                   DescribeException(std::current_exception())));
            }
        }

        // 画像を候補と比べ、shot に判定と誤差を入れる。候補が無ければ今の描画を書いて "new" にする。
        bool CompareShot(Shot& shot, const std::filesystem::path& candidate, const ImageTolerance& tolerance)
        {
            if (!std::filesystem::exists(candidate))
            {
                std::error_code error;
                std::filesystem::create_directories(candidate.parent_path(), error);
                if (!Asset::SaveImagePng(candidate, shot.image.pixels, shot.image.width, shot.image.height))
                {
                    LogError(std::format("候補を書けない: {}", candidate.string()));
                    return false;
                }
                shot.vrt = "new";
                return true;
            }
            const auto loaded = Asset::LoadImagePng(candidate);
            if (!loaded)
            {
                LogError(std::format("候補を読めない: {}", candidate.string()));
                return false;
            }
            if (loaded->width != shot.image.width || loaded->height != shot.image.height)
            {
                LogError(std::format("visual: 画像の大きさが候補と違う: {}", candidate.string()));
                shot.vrt = "fail";
                shot.is_size_different = true;
                return true;
            }
            const auto difference =
                CompareImages(loaded->pixels, shot.image.pixels, shot.image.width, shot.image.height);
            shot.mean_absolute_error = difference.mean_absolute_error;
            shot.max_error = difference.max_error;
            const bool within_tolerance = difference.mean_absolute_error <= tolerance.mean_absolute_error &&
                                          difference.max_error <= tolerance.max_error;
            shot.vrt = within_tolerance ? "pass" : "fail";
            return true;
        }
    }

    int32_t RunVisualItem(RenderHardwareInterface::Device& device, const std::filesystem::path& item_path,
                          const std::filesystem::path& images_directory)
    {
        const std::string feature = item_path.parent_path().filename().string();
        const std::string item_name = item_path.stem().string();
        const std::string key = feature + "/" + item_name;
        const std::filesystem::path tests_directory = GetTestDataDirectory().parent_path();
        const std::filesystem::path repo_root = tests_directory.parent_path();
        const std::filesystem::path work_directory = repo_root / "Build" / "visual" / feature;
        const std::filesystem::path image_directory = tests_directory / "Images" / "Visual";
        const auto plan = LoadPlan(item_path, repo_root, tests_directory / "tolerances.json");
        if (!plan)
        {
            LogError(plan.error());
            return ExitCode::BAD_ARGUMENTS;
        }
        const auto tolerance = LoadImageTolerance(tests_directory / "tolerances.json");
        if (!tolerance)
        {
            LogError(tolerance.error());
            return ExitCode::BAD_ARGUMENTS;
        }

        // 画像は、撮り手（Tests/VisualCapture）がエディタと同じ経路で撮って置いたものを読む。
        std::vector<Shot> shots;
        for (const Variant& variant : plan->variants)
        {
            const std::filesystem::path image_path = images_directory / (variant.name + ".png");
            auto loaded = Asset::LoadImagePng(image_path);
            if (!loaded)
            {
                LogError(std::format("撮った画像を読めない: {}", image_path.string()));
                return ExitCode::MISSING_DATA;
            }
            Shot shot{.name = variant.name};
            shot.image.width = loaded->width;
            shot.image.height = loaded->height;
            shot.image.pixels = std::move(loaded->pixels);
            shots.push_back(std::move(shot));
        }
        // Debug Layer のメッセージの数は、描いた側（撮り手が起こした Runtime）のものを使う。
        uint32_t debug_message_count = 0;
        try
        {
            const auto capture_text = ReadTextFile(images_directory / "capture.json");
            if (!capture_text)
            {
                LogError(capture_text.error());
                return ExitCode::MISSING_DATA;
            }
            debug_message_count = nlohmann::json::parse(*capture_text).at("debug_layer_messages").get<uint32_t>();
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            LogError(std::format("capture.json を読めない: {}", DescribeException(std::current_exception())));
            return ExitCode::MISSING_DATA;
        }

        // VRT。画像ごとに候補と比べ、組で 1 つの判定にする。
        bool has_new = false;
        bool has_difference = false;
        bool has_size_difference = false;
        nlohmann::json images_json = nlohmann::json::array();
        for (Shot& shot : shots)
        {
            if (!CompareShot(shot, image_directory / feature / item_name / (shot.name + ".png"), *tolerance))
            {
                return ExitCode::BAD_ARGUMENTS;
            }
            has_new = has_new || shot.vrt == "new";
            has_difference = has_difference || shot.vrt == "fail";
            has_size_difference = has_size_difference || shot.is_size_different;
            images_json.push_back({{"variant", shot.name},
                                   {"vrt", shot.vrt},
                                   {"mean_absolute_error", shot.mean_absolute_error},
                                   {"max_error", shot.max_error}});
        }
        const std::filesystem::path manifest_path = image_directory / "manifest.json";
        auto manifest = Asset::ImageManifest::Load(manifest_path);
        if (!manifest)
        {
            LogError(std::format("マニフェストを読めない: {}", manifest_path.string()));
            return ExitCode::BAD_ARGUMENTS;
        }
        const std::string_view gpu_name = device.GetAdapterName();
        const std::string_view driver_version = device.GetDriverVersion();
        const auto entry = manifest->Find(key);
        const bool is_stale = entry && (entry->gpu_name != gpu_name || entry->driver_version != driver_version);
        // 承認は組ごと。1 枚でも候補を書き直したら、組の全体を承認待ちに戻す。
        const bool is_approved = entry && entry->approved && !has_new;
        if (!entry || has_new)
        {
            manifest->Set(
                key,
                {.approved = false, .gpu_name = std::string(gpu_name), .driver_version = std::string(driver_version)});
            if (!manifest->Save(manifest_path))
            {
                return ExitCode::BAD_ARGUMENTS;
            }
        }
        // GPU かドライバが違うと、誤差は合否にしない（CompareWithCandidate と同じ）。大きさの違いは FAIL のまま。
        const bool is_failed = has_size_difference || (has_difference && !is_stale);
        const std::string_view vrt = is_failed ? "fail" : has_new ? "new" : is_stale ? "stale" : "pass";

        // 応答の検査。領域の値を order の順に並べ、隣どうしが閾値を超えて増えているかを見る。
        // unchanged は、どの値も order の先頭（Off）と比べる（隣どうしだと、少しずつの変化を見逃すため）。
        bool is_response_passed = true;
        nlohmann::json responses_json = nlohmann::json::array();
        for (const Response& response : plan->responses)
        {
            bool is_passed = true;
            double previous = 0.0;
            nlohmann::json values_json = nlohmann::json::array();
            for (size_t index = 0; index < response.order.size(); ++index)
            {
                const Shot& shot = *std::ranges::find(shots, response.order[index], &Shot::name);
                const RegionStats stats =
                    MeasureRegion(shot.image.pixels, shot.image.width, shot.image.height, response.rect);
                const double value = ReadMetric(stats, response.metric).value_or(0.0);
                nlohmann::json value_json = {{"variant", shot.name}, {"value", value}};
                if (index > 0)
                {
                    const ResponseResult result = EvaluateResponse(
                        previous, value,
                        {.relative_threshold = response.threshold, .is_unchanged = response.is_unchanged});
                    is_passed = is_passed && result.passed;
                    value_json["relative_change"] = result.relative_change;
                }
                values_json.push_back(std::move(value_json));
                if (index == 0 || !response.is_unchanged)
                {
                    previous = value;
                }
            }
            is_response_passed = is_response_passed && is_passed;
            responses_json.push_back({{"region", response.region},
                                      {"metric", response.metric},
                                      {"expect", response.is_unchanged ? "unchanged" : "increase"},
                                      {"threshold", response.threshold},
                                      {"passed", is_passed},
                                      {"values", std::move(values_json)}});
        }

        const std::string_view response_result = is_response_passed ? "pass" : "fail";
        const nlohmann::json result_json = {{"name", key},
                                            {"approved", is_approved},
                                            {"vrt", vrt},
                                            {"response", response_result},
                                            {"debug_layer_messages", debug_message_count},
                                            {"images", std::move(images_json)},
                                            {"responses", std::move(responses_json)}};
        if (!WriteTextFile(work_directory / (item_name + ".json"), result_json.dump(2) + "\n"))
        {
            return ExitCode::FAIL;
        }
        LogInfo(std::format("visual: item={} vrt={} response={} debug_layer_messages={}", key, vrt, response_result,
                            debug_message_count));
        if (debug_message_count > 0 || !is_response_passed || is_failed)
        {
            return ExitCode::FAIL;
        }
        return vrt == "pass" ? ExitCode::PASS : ExitCode::GOLDEN_STALE;
    }
}

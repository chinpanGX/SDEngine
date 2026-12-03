#include "pch.h"

#include "Asset/ImageManifest.h"

#include <fstream>

#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Core/TerminateHandler.h"

namespace SDEngine::Asset
{
    namespace
    {
        // JSON の例外（nlohmann）は、ファイルを読み書きする関数の中で捕まえて Result に変える。
        Result<void> LogJsonFailure(std::string_view what)
        {
            LogError(std::format("マニフェストを扱えない: {}: {}", what, DescribeException(std::current_exception())));
            return std::unexpected(E_FAIL);
        }
    }

    Result<ImageManifest> ImageManifest::Load(const std::filesystem::path& path)
    {
        ImageManifest manifest;
        if (!std::filesystem::exists(path))
        {
            return manifest;
        }
        try
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
            {
                return std::unexpected(HRESULT_FROM_WIN32(ERROR_OPEN_FAILED));
            }
            const auto json = nlohmann::json::parse(stream);
            for (const auto& [name, value] : json.at("images").items())
            {
                manifest.entries[name] = {.approved = value.at("approved").get<bool>(),
                                          .gpu_name = value.at("gpu_name").get<std::string>(),
                                          .driver_version = value.at("driver_version").get<std::string>(),
                                          .args = value.value("args", std::vector<std::string>{}),
                                          .scene = value.value("scene", std::string{}),
                                          .kind = value.value("kind", std::string{}),
                                          .requires_raytracing = value.value("requires_raytracing", false)};
            }
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            const auto failed = LogJsonFailure(path.string());
            return std::unexpected(failed.error());
        }
        return manifest;
    }

    Result<void> ImageManifest::Save(const std::filesystem::path& path) const
    {
        try
        {
            nlohmann::json images = nlohmann::json::object();
            for (const auto& [name, entry] : this->entries)
            {
                images[name] = {{"approved", entry.approved},
                                {"gpu_name", entry.gpu_name},
                                {"driver_version", entry.driver_version}};
                if (!entry.args.empty())
                {
                    images[name]["args"] = entry.args;
                }
                if (!entry.scene.empty())
                {
                    images[name]["scene"] = entry.scene;
                }
                if (!entry.kind.empty())
                {
                    images[name]["kind"] = entry.kind;
                }
                if (entry.requires_raytracing)
                {
                    images[name]["requires_raytracing"] = true;
                }
            }
            const nlohmann::json json = {{"images", images}};
            std::ofstream stream(path, std::ios::binary | std::ios::trunc);
            if (!stream)
            {
                return std::unexpected(HRESULT_FROM_WIN32(ERROR_OPEN_FAILED));
            }
            // 末尾に改行を付ける（.editorconfig）。画像が増えたときの差分を、項目の行だけにするため 2 字下げにする。
            stream << json.dump(2) << '\n';
            stream.flush();
            if (!stream)
            {
                return std::unexpected(HRESULT_FROM_WIN32(ERROR_WRITE_FAULT));
            }
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            return LogJsonFailure(path.string());
        }
        return {};
    }

    std::optional<ImageManifestEntry> ImageManifest::Find(std::string_view name) const
    {
        const auto found = this->entries.find(name);
        if (found == this->entries.end())
        {
            return std::nullopt;
        }
        return found->second;
    }

    void ImageManifest::Set(std::string name, ImageManifestEntry entry)
    {
        this->entries[std::move(name)] = std::move(entry);
    }

    std::vector<std::string> ImageManifest::GetNames() const
    {
        std::vector<std::string> names;
        names.reserve(this->entries.size());
        for (const auto& [name, entry] : this->entries)
        {
            names.push_back(name);
        }
        return names;
    }
}

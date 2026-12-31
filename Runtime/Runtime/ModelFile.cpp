#include "Runtime/ModelFile.h"

#include <cctype>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>

#include "Asset/FbxImporter.h"
#include "Asset/GltfImporter.h"
#include "Asset/Vrm/VrmImporter.h"

namespace SDEngine
{
    namespace
    {
        std::filesystem::path FromUtf8(const std::string& text)
        {
            return std::filesystem::path(std::u8string(text.begin(), text.end()));
        }

        std::string ToLowerExtension(const std::string& path)
        {
            std::string extension = FromUtf8(path).extension().string();
            for (char& character : extension)
            {
                character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            }
            return extension;
        }

        std::optional<std::string> ReadText(const std::filesystem::path& path)
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
            {
                return std::nullopt;
            }
            std::ostringstream buffer;
            buffer << stream.rdbuf();
            return buffer.str();
        }
    }

    Result<ModelFileContent, std::string> LoadModelFile(const std::filesystem::path& project_root,
                                                        const std::string& path)
    {
        const std::filesystem::path full_path = project_root / FromUtf8(path);
        const std::string full_utf8 = [&] {
            const std::u8string utf8 = full_path.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }();

        ModelFileContent content;
        const std::string extension = ToLowerExtension(path);
        Result<Asset::ModelData> imported = std::unexpected(E_FAIL);
        if (extension == ".gltf" || extension == ".glb")
        {
            imported = Asset::ImportGltf(full_utf8);
        }
        else if (extension == ".vrm")
        {
            // VRM 1.0（MToon）。ModelData は glTF と同じに扱い、MToon の値は別に持つ。
            auto vrm = Asset::ImportVrm(full_utf8);
            if (vrm)
            {
                imported = std::move(vrm->model);
                content.mtoon_materials = std::move(vrm->materials);
            }
            else
            {
                imported = std::unexpected(vrm.error().code);
            }
        }
        else if (extension == ".fbx")
        {
            imported = Asset::ImportFbx(full_utf8);
        }
        else
        {
            return std::unexpected(std::format("{} はメッシュを持つモデルとして読めない形式", path));
        }
        if (!imported)
        {
            return std::unexpected(
                std::format("{} を読めない: 0x{:08X}", path, static_cast<uint32_t>(imported.error())));
        }
        content.model = std::move(*imported);

        const std::string meta_path = path + ".meta";
        const auto meta_text = ReadText(project_root / FromUtf8(meta_path));
        if (!meta_text)
        {
            return std::unexpected(std::format("{} を読めない", meta_path));
        }
        auto meta = Asset::ReadMetaFile(*meta_text);
        if (!meta)
        {
            return std::unexpected(std::format("{} を読めない: {}", meta_path, meta.error().message));
        }
        content.meta = std::move(*meta);
        return content;
    }
}

#include "Runtime/ModelLibrary.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <format>
#include <fstream>
#include <sstream>
#include <nlohmann/json.hpp>

#include "Asset/BuiltinAssets.h"
#include "Asset/FbxImporter.h"
#include "Asset/GltfImporter.h"
#include "Asset/MetaFile.h"
#include "Asset/Vrm/VrmImporter.h"
#include "Core/Log.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Render";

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

        // マテリアルのテクスチャの項目（key）を、guid のテクスチャのファイルに差し替える。guid が空なら、
        // 上書きを外して元のテクスチャへ戻す。失敗の値は警告の文。文が空の失敗は、警告の要らないもの。
        // どのスレッドからも呼べる。
        Result<void, std::string> OverrideTexture(LoadedModel& model, const Asset::AssetRegistry& registry,
                                                  const std::filesystem::path& project_root, size_t material,
                                                  std::string_view key, const std::string& guid)
        {
            Asset::MToonTextureRef* slot = Asset::FindMToonTextureSlot(model.mtoon_materials[material], key);
            if (slot == nullptr)
            {
                return std::unexpected(std::string());
            }
            int32_t index = -1;
            if (guid.empty())
            {
                // 上書きを外す: .vrm を読んだときの番号へ戻す。
                index = Asset::FindMToonTextureSlot(model.original_mtoon_materials[material], key)->texture;
            }
            else if (const auto known = model.override_textures.find(guid); known != model.override_textures.end())
            {
                index = known->second;
            }
            else
            {
                const auto path = registry.FindPath(guid);
                const std::string extension = path ? ToLowerExtension(std::string(*path)) : std::string();
                if (path && extension != ".png" && extension != ".dds")
                {
                    return std::unexpected(std::format(
                        "{} の {} のアセット（GUID {}）はテクスチャでない（上書きしない）", model.path, key, guid));
                }
                const auto bytes = path ? ReadText(project_root / FromUtf8(std::string(*path))) : std::nullopt;
                if (!bytes)
                {
                    return std::unexpected(std::format("{} の {} のテクスチャ（GUID {}）を読めない（上書きしない）",
                                                       model.path, key, guid));
                }
                Asset::TextureRef texture;
                texture.name = std::string(*path);
                texture.kind = Asset::TextureRef::Kind::Embedded;
                texture.data.assign(reinterpret_cast<const std::byte*>(bytes->data()),
                                    reinterpret_cast<const std::byte*>(bytes->data()) + bytes->size());
                index = static_cast<int32_t>(model.data.textures.size());
                model.data.textures.push_back(std::move(texture));
                model.override_textures.emplace(guid, index);
            }
            slot->texture = index;
            return {};
        }
    }

    size_t ModelLibrary::KeyHash::operator()(const Key& key) const noexcept
    {
        const size_t guid_hash = GuidHash{}(key.guid);
        const size_t file_hash = std::hash<int64_t>{}(key.file_id);
        return guid_hash ^ (file_hash + 0x9E3779B97F4A7C15ull + (guid_hash << 6) + (guid_hash >> 2));
    }

    ModelLibrary::ModelLibrary(const Asset::AssetRegistry& registry_, std::filesystem::path project_root_)
        : registry(registry_), project_root(std::move(project_root_))
    {
    }

    uint32_t ModelLibrary::GetModelCount() const noexcept
    {
        return static_cast<uint32_t>(this->models.size());
    }

    const Asset::ModelData& ModelLibrary::GetModel(uint32_t model) const
    {
        return this->models.at(model).data;
    }

    std::span<const Asset::MToonMaterialDesc> ModelLibrary::GetMToonMaterials(uint32_t model) const
    {
        return this->models.at(model).mtoon_materials;
    }

    std::span<const RenderPipeline::GpuModel> ModelLibrary::GetGpuModels() const noexcept
    {
        return this->gpu_models;
    }

    bool ModelLibrary::IsUploaded(uint32_t model) const
    {
        return this->models.at(model).uploaded;
    }

    Result<LoadedModel, std::string> ReadModelFile(const Asset::AssetRegistry& registry,
                                                   const std::filesystem::path& project_root, const std::string& path)
    {
        const std::filesystem::path full_path = project_root / FromUtf8(path);
        const std::string full_utf8 = [&] {
            const std::u8string utf8 = full_path.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }();

        const std::string extension = ToLowerExtension(path);
        Result<Asset::ModelData> imported = std::unexpected(E_FAIL);
        std::vector<Asset::MToonMaterialDesc> mtoon_materials;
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
                mtoon_materials = std::move(vrm->materials);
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
            return std::unexpected(std::format("{} はメッシュを持つモデルとして読めない形式（描かない）", path));
        }
        if (!imported)
        {
            return std::unexpected(
                std::format("{} を読めない: 0x{:08X}（描かない）", path, static_cast<uint32_t>(imported.error())));
        }

        LoadedModel model;
        model.path = path;
        model.data = std::move(*imported);
        model.original_mtoon_materials = mtoon_materials;
        model.mtoon_materials = std::move(mtoon_materials);

        const std::string meta_path = path + ".meta";
        const auto meta_text = ReadText(project_root / FromUtf8(meta_path));
        if (!meta_text)
        {
            return std::unexpected(std::format("{} を読めない（描かない）", meta_path));
        }
        const auto meta = Asset::ReadMetaFile(*meta_text);
        if (!meta)
        {
            return std::unexpected(std::format("{} を読めない: {}（描かない）", meta_path, meta.error().message));
        }
        for (const Asset::MetaSubAsset& sub_asset : meta->sub_assets)
        {
            if (sub_asset.type == "Mesh")
            {
                model.mesh_file_ids.push_back(sub_asset.file_id);
            }
            else if (sub_asset.type == "Material")
            {
                model.material_file_ids.push_back(sub_asset.file_id);
            }
        }

        // .vrm の MToon の上書き（vrmMaterialOverrides）を、読んだ値へ当てる。.vrm 本体は変えない。
        for (const Asset::MetaVrmMaterialOverride& override_values : meta->vrm_material_overrides)
        {
            const auto material = static_cast<size_t>(override_values.material_index);
            if (override_values.material_index < 0 || material >= model.mtoon_materials.size())
            {
                model.warnings.push_back(
                    std::format("{} の vrmMaterialOverrides の materialIndex {} は範囲の外（無視する）", meta_path,
                                override_values.material_index));
                continue;
            }
            Asset::ApplyVrmMaterialOverrides(model.mtoon_materials[material], override_values);
            for (const auto& [key, guid] : override_values.texture_guids)
            {
                if (const auto applied = OverrideTexture(model, registry, project_root, material, key, guid);
                    !applied && !applied.error().empty())
                {
                    model.warnings.push_back(applied.error());
                }
            }
        }

        return model;
    }

    std::optional<uint32_t> ModelLibrary::LoadModel(const std::string& path)
    {
        // 中身を捨てた行は、読み直して同じ番号に入れる。
        if (const auto known = this->model_by_path.find(path);
            known != this->model_by_path.end() && (!known->second || this->models[*known->second].is_loaded))
        {
            return known->second;
        }
        ++this->file_read_count;
        return this->Store(path, ReadModelFile(this->registry, this->project_root, path));
    }

    std::optional<uint32_t> ModelLibrary::Store(const std::string& path, Result<LoadedModel, std::string>&& loaded)
    {
        if (!loaded)
        {
            // 読めなかったことも覚える（警告は最初の 1 回だけ）。
            LogWarning(LOG_CATEGORY, loaded.error());
            this->model_by_path[path] = std::nullopt;
            return std::nullopt;
        }
        for (const std::string& warning : loaded->warnings)
        {
            LogWarning(LOG_CATEGORY, warning);
        }
        // 中身を捨てた行があれば、同じ番号に入れる（番号を覚えている側が、別のモデルを指さないように）。
        const auto known = this->model_by_path.find(path);
        const bool has_row = known != this->model_by_path.end() && known->second.has_value();
        const uint32_t index = has_row ? *known->second : static_cast<uint32_t>(this->models.size());
        if (!has_row)
        {
            this->models.emplace_back();
            this->gpu_models.emplace_back();
            this->model_by_path[path] = index;
        }
        Model& model = this->models[index];
        static_cast<LoadedModel&>(model) = std::move(*loaded);
        model.is_loaded = true;
        // 保存していない編集を、.meta の値のあとで当てる。
        for (const auto& [doc_path, text] : model.vrm_edits)
        {
            const nlohmann::json value = nlohmann::json::parse(text, nullptr, false);
            if (!value.is_discarded())
            {
                (void)this->ApplyVrmEdit(index, doc_path, value);
            }
        }
        return index;
    }

    bool ModelLibrary::IsKnown(std::string_view path) const
    {
        const auto known = this->model_by_path.find(std::string(path));
        return known != this->model_by_path.end() && (!known->second || this->models[*known->second].is_loaded);
    }

    bool ModelLibrary::IsLoaded(uint32_t model) const
    {
        return this->models.at(model).is_loaded;
    }

    std::optional<uint32_t> ModelLibrary::FindLoadedModel(const AssetRef& reference) const
    {
        if (reference == AssetRef{})
        {
            return std::nullopt;
        }
        if (Asset::AssetGuid(reference.guid) == Asset::BuiltinAssets::GetGuid())
        {
            return this->builtin_model;
        }
        const auto path = this->registry.FindPath(reference.guid.ToString());
        if (!path)
        {
            return std::nullopt;
        }
        const auto known = this->model_by_path.find(std::string(*path));
        if (known == this->model_by_path.end() || !known->second || !this->models[*known->second].is_loaded)
        {
            return std::nullopt;
        }
        return known->second;
    }

    uint32_t ModelLibrary::ReleaseUnused(std::span<const uint32_t> used, RenderPipeline::ModelUploader& uploader)
    {
        uint32_t released = 0;
        for (uint32_t index = 0; index < this->models.size(); ++index)
        {
            Model& model = this->models[index];
            if (!model.is_loaded || this->builtin_model == index || std::ranges::contains(used, index))
            {
                continue;
            }
            if (model.uploaded)
            {
                uploader.Release(std::move(this->gpu_models[index]));
            }
            this->gpu_models[index] = {};
            Model emptied;
            emptied.path = std::move(model.path);
            emptied.vrm_edits = std::move(model.vrm_edits);
            model = std::move(emptied);
            ++released;
        }
        if (released > 0)
        {
            // 捨てたモデルを指す引きの結果を消す。次に引いたときに、読み直す。
            std::erase_if(this->resolved, [this](const auto& entry) {
                return entry.second.found && !this->models[entry.second.model].is_loaded;
            });
        }
        return released;
    }

    bool ModelLibrary::AddLoaded(const std::string& path, Result<LoadedModel, std::string>&& loaded,
                                 Result<RenderPipeline::GpuModel, RenderPipeline::TextureDecodeError>&& gpu)
    {
        if (this->IsKnown(path))
        {
            return false;
        }
        const std::optional<uint32_t> index = this->Store(path, std::move(loaded));
        if (!index)
        {
            return true;
        }
        if (gpu)
        {
            this->gpu_models[*index] = std::move(*gpu);
            this->models[*index].uploaded = true;
            // 受け取った GPU の物は、保存していない編集を当てる前の中身。次の UploadPending で載せ直す。
            this->models[*index].reupload = !this->models[*index].vrm_edits.empty();
            return true;
        }
        this->models[*index].upload_failed = true;
        if (!gpu.error().message.empty())
        {
            LogError(gpu.error().message);
        }
        LogError(LOG_CATEGORY,
                 std::format("{} を GPU に載せられない: 0x{:08X}", path, static_cast<uint32_t>(gpu.error().code)));
        return true;
    }

    uint32_t ModelLibrary::GetFileReadCount() const noexcept
    {
        return this->file_read_count;
    }

    uint32_t ModelLibrary::LoadBuiltinModel()
    {
        if (this->builtin_model)
        {
            return *this->builtin_model;
        }
        Model model;
        model.is_loaded = true;
        model.path = "(builtin)";
        model.data = Asset::BuiltinAssets::CreateModelData();
        // CreateModelData は、表の順に、種類ごとに並べる。
        for (const Asset::BuiltinAssetInfo& asset : Asset::BuiltinAssets::GetAssets())
        {
            // メッシュと Lit の材質のほか（シェーダ、フォント、画像、粒の材質）は、モデルの中身ではない。
            if (asset.kind == Asset::BuiltinAssetKind::Mesh)
            {
                model.mesh_file_ids.push_back(asset.file_id);
            }
            else if (asset.kind == Asset::BuiltinAssetKind::Material)
            {
                model.material_file_ids.push_back(asset.file_id);
            }
        }
        const uint32_t index = static_cast<uint32_t>(this->models.size());
        this->models.push_back(std::move(model));
        this->gpu_models.emplace_back();
        this->builtin_model = index;
        return index;
    }

    ModelLibrary::Resolved ModelLibrary::ResolveUncached(const AssetRef& reference)
    {
        const std::string guid_text = reference.guid.ToString();
        std::optional<uint32_t> model_index;
        if (Asset::AssetGuid(reference.guid) == Asset::BuiltinAssets::GetGuid())
        {
            // 内蔵アセットにはファイルも .meta も無いので、GUID の表を引かない。
            model_index = this->LoadBuiltinModel();
        }
        else
        {
            const auto path = this->registry.FindPath(guid_text);
            if (!path)
            {
                LogWarning(LOG_CATEGORY, std::format("GUID {} のアセットが GUID の表に無い（fileID {}。描かない）",
                                                     guid_text, reference.file_id));
                return {};
            }
            model_index = this->LoadModel(std::string(*path));
        }
        if (!model_index)
        {
            return {};
        }
        const Model& model = this->models[*model_index];
        for (size_t index = 0; index < model.mesh_file_ids.size(); ++index)
        {
            if (model.mesh_file_ids[index] == reference.file_id)
            {
                if (index >= model.data.meshes.size())
                {
                    break;
                }
                return {.found = true,
                        .type = SubAssetType::Mesh,
                        .model = *model_index,
                        .index = static_cast<uint32_t>(index)};
            }
        }
        for (size_t index = 0; index < model.material_file_ids.size(); ++index)
        {
            if (model.material_file_ids[index] == reference.file_id)
            {
                if (index >= model.data.materials.size())
                {
                    break;
                }
                return {.found = true,
                        .type = SubAssetType::Material,
                        .model = *model_index,
                        .index = static_cast<uint32_t>(index)};
            }
        }
        LogWarning(LOG_CATEGORY, std::format("{} に fileID {} のメッシュ、マテリアルが無い（描かない）", model.path,
                                             reference.file_id));
        return {};
    }

    ModelLibrary::Resolved& ModelLibrary::Resolve(const AssetRef& reference)
    {
        const Key key{.guid = reference.guid, .file_id = reference.file_id};
        if (const auto cached = this->resolved.find(key); cached != this->resolved.end())
        {
            return cached->second;
        }
        const Resolved result = this->ResolveUncached(reference);
        return this->resolved.emplace(key, result).first->second;
    }

    std::optional<ResolvedMesh> ModelLibrary::FindMesh(const AssetRef& reference)
    {
        if (reference == AssetRef{})
        {
            return std::nullopt;
        }
        Resolved& result = this->Resolve(reference);
        if (result.found && result.type != SubAssetType::Mesh && !result.type_warned)
        {
            result.type_warned = true;
            LogWarning(LOG_CATEGORY,
                       std::format("fileID {} はメッシュでなくマテリアル（描かない）", reference.file_id));
        }
        if (!result.found || result.type != SubAssetType::Mesh)
        {
            return std::nullopt;
        }
        return ResolvedMesh{.model = result.model, .mesh = result.index};
    }

    bool ModelLibrary::IsLitMaterialFile(const AssetRef& reference)
    {
        if (reference == AssetRef{})
        {
            return false;
        }
        // 既定の粒の材質は、MaterialCache で引く形にする。空の材質にすると、メッシュが持つ白の材質で描かれるため
        // （MaterialCache が、描かずに警告を 1 回書く）。
        if (Asset::AssetGuid(reference.guid) == Asset::BuiltinAssets::GetGuid())
        {
            return reference == Asset::BuiltinAssets::GetDefaultParticleMaterial();
        }
        const Key key{.guid = reference.guid, .file_id = reference.file_id};
        if (const auto known = this->material_files.find(key); known != this->material_files.end())
        {
            return known->second;
        }
        const auto path = this->registry.FindPath(reference.guid.ToString());
        const bool is_material = path && ToLowerExtension(std::string(*path)) == ".mat";
        this->material_files.emplace(key, is_material);
        return is_material;
    }

    std::optional<ResolvedMaterial> ModelLibrary::FindMaterial(const AssetRef& reference)
    {
        if (reference == AssetRef{} || this->IsLitMaterialFile(reference))
        {
            return std::nullopt;
        }
        Resolved& result = this->Resolve(reference);
        if (result.found && result.type != SubAssetType::Material && !result.type_warned)
        {
            result.type_warned = true;
            LogWarning(LOG_CATEGORY,
                       std::format("fileID {} はマテリアルでなくメッシュ（無参照として扱う）", reference.file_id));
        }
        if (!result.found || result.type != SubAssetType::Material)
        {
            return std::nullopt;
        }
        return ResolvedMaterial{.model = result.model, .material = result.index};
    }

    bool ModelLibrary::ApplyTextureOverride(Model& model, size_t material, std::string_view key,
                                            const std::string& guid)
    {
        const auto applied = OverrideTexture(model, this->registry, this->project_root, material, key, guid);
        if (!applied && !applied.error().empty())
        {
            LogWarning(LOG_CATEGORY, applied.error());
        }
        return applied.has_value();
    }

    bool ModelLibrary::ApplyVrmMaterialPatch(const std::string& path, std::string_view doc_path,
                                             const nlohmann::json& value)
    {
        const auto known = this->model_by_path.find(path);
        if (known == this->model_by_path.end() || !known->second)
        {
            return false;
        }
        Model& model = this->models[*known->second];
        // 中身を捨てているあいだに届いた値は、控えるだけにする。読み直したときに当てる。
        if (model.is_loaded && !this->ApplyVrmEdit(*known->second, doc_path, value))
        {
            return false;
        }
        std::string text = value.dump();
        if (const auto same = std::ranges::find(model.vrm_edits, doc_path, &std::pair<std::string, std::string>::first);
            same != model.vrm_edits.end())
        {
            same->second = std::move(text);
        }
        else
        {
            model.vrm_edits.emplace_back(std::string(doc_path), std::move(text));
        }
        return true;
    }

    bool ModelLibrary::ApplyVrmEdit(uint32_t index, std::string_view doc_path, const nlohmann::json& value)
    {
        Model& model = this->models[index];
        // テクスチャの参照は guid を持つ object。null は上書きを外す印（元のテクスチャへ戻す）。
        const auto texture_guid =
            value.is_null() ? std::optional<std::string>(std::string()) : Asset::ReadVrmTextureGuid(value);
        if (texture_guid)
        {
            // vrmMaterialOverrides/<index>/<key> のテクスチャの参照。
            constexpr std::string_view PREFIX = "vrmMaterialOverrides/";
            const size_t slash = doc_path.find('/', PREFIX.size());
            size_t material = 0;
            if (!doc_path.starts_with(PREFIX) || slash == std::string_view::npos ||
                std::from_chars(doc_path.data() + PREFIX.size(), doc_path.data() + slash, material).ptr !=
                    doc_path.data() + slash ||
                material >= model.mtoon_materials.size() ||
                !this->ApplyTextureOverride(model, material, doc_path.substr(slash + 1), *texture_guid))
            {
                return false;
            }
            model.reupload = model.uploaded;
            return true;
        }
        if (!Asset::ApplyVrmMaterialPatch(model.mtoon_materials, doc_path, value))
        {
            return false;
        }
        // 載せたモデルは、GPU 側の値だけを書き直す（テクスチャは変えない）。
        if (model.uploaded)
        {
            auto& gpu_materials = this->gpu_models[index].mtoon_materials;
            for (size_t i = 0; i < gpu_materials.size() && i < model.mtoon_materials.size(); ++i)
            {
                RenderPipeline::ApplyMToonScalars(gpu_materials[i], model.mtoon_materials[i]);
            }
        }
        return true;
    }

    Result<void> ModelLibrary::UploadPending(RenderPipeline::ModelUploader& uploader)
    {
        std::optional<HRESULT> first_failure;
        for (size_t index = 0; index < this->models.size(); ++index)
        {
            Model& model = this->models[index];
            // 中身を捨てた行は載せない。載せると、空の中身で「載せた」になり、読み直した中身が載らない。
            if (!model.is_loaded)
            {
                continue;
            }
            if (model.reupload && model.uploaded)
            {
                uploader.Release(std::move(this->gpu_models[index]));
                this->gpu_models[index] = {};
                model.uploaded = false;
            }
            model.reupload = false;
            if (model.uploaded || model.upload_failed)
            {
                continue;
            }
            auto uploaded = uploader.Upload(model.data, model.mtoon_materials);
            if (!uploaded)
            {
                model.upload_failed = true;
                LogError(LOG_CATEGORY, std::format("{} を GPU に載せられない: 0x{:08X}", model.path,
                                                   static_cast<uint32_t>(uploaded.error())));
                if (!first_failure)
                {
                    first_failure = uploaded.error();
                }
                continue;
            }
            this->gpu_models[index] = std::move(*uploaded);
            model.uploaded = true;
        }
        if (first_failure)
        {
            return std::unexpected(*first_failure);
        }
        return {};
    }

    void ModelLibrary::ReleaseAll(RenderPipeline::ModelUploader& uploader)
    {
        for (size_t index = 0; index < this->models.size(); ++index)
        {
            if (this->models[index].uploaded)
            {
                uploader.Release(std::move(this->gpu_models[index]));
                this->gpu_models[index] = {};
                this->models[index].uploaded = false;
            }
        }
    }
}

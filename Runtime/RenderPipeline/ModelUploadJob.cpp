#include "pch.h"

#include "RenderPipeline/ModelUploadJob.h"

#include <atomic>
#include <unordered_map>

#include "Core/Assert.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;

        // シェーダ（EditorMesh.hlsl）が、頂点を 32 バイトの並びで読む。
        static_assert(sizeof(Asset::Vertex) == 32);

        Asset::TextureImage MakeWhiteImage()
        {
            Asset::TextureImage image;
            image.format = Asset::TextureFormat::Rgba8Unorm;
            image.width = 1;
            image.height = 1;
            image.mips.push_back({.width = 1, .height = 1, .pixels = {255, 255, 255, 255}});
            return image;
        }

        // 載せたプリミティブに振る番号。裏のスレッドのジョブと同時に振っても重ならないように、atomic にする。
        std::atomic<uint64_t> next_upload_id{1};
    }

    UploadBudget::UploadBudget(uint64_t limit_bytes_) noexcept : limit_bytes(limit_bytes_)
    {
    }

    bool UploadBudget::TryTake(uint64_t bytes) noexcept
    {
        if (this->taken_count != 0 && (bytes > this->limit_bytes || this->used_bytes > this->limit_bytes - bytes))
        {
            return false;
        }
        this->used_bytes += bytes;
        ++this->taken_count;
        return true;
    }

    uint64_t UploadBudget::GetUsedBytes() const noexcept
    {
        return this->used_bytes;
    }

    uint32_t UploadBudget::GetTakenCount() const noexcept
    {
        return this->taken_count;
    }

    Result<DecodedModelTextures, TextureDecodeError> DecodeModelTextures(
        const Asset::ModelData& source, std::span<const Asset::MToonMaterialDesc> mtoon)
    {
        DecodedModelTextures decoded;
        const auto next_index = [&decoded] { return static_cast<uint32_t>(decoded.images.size() + 1); };

        // 同じパスは 1 回だけ読む。
        std::unordered_map<std::string, uint32_t> texture_slots;
        decoded.material_textures.reserve(source.materials.size());
        for (const Asset::MaterialData& material : source.materials)
        {
            uint32_t texture_index = 0;
            // 埋め込みのテクスチャは ModelData::textures の番号で指す。外部のファイルは、パスで指してもよい。
            const Asset::TextureRef* embedded = nullptr;
            if (material.base_color_texture >= 0 &&
                static_cast<size_t>(material.base_color_texture) < source.textures.size())
            {
                const Asset::TextureRef& reference = source.textures[static_cast<size_t>(material.base_color_texture)];
                if (reference.kind == Asset::TextureRef::Kind::Embedded)
                {
                    embedded = &reference;
                }
            }
            const std::string& texture_path = material.base_color_texture_path;
            if (embedded != nullptr || !texture_path.empty())
            {
                const std::string slot_key =
                    embedded != nullptr ? std::format("#embedded:{}", material.base_color_texture) : texture_path;
                const auto found = texture_slots.find(slot_key);
                if (found != texture_slots.end())
                {
                    texture_index = found->second;
                }
                else
                {
                    auto image = embedded != nullptr
                                     ? Asset::ImportTextureFromMemory(embedded->data, Asset::ColorSpace::Srgb)
                                     : Asset::ImportTexture(texture_path, Asset::ColorSpace::Srgb);
                    if (!image)
                    {
                        return std::unexpected(
                            TextureDecodeError{.code = image.error(),
                                               .message = std::format("テクスチャを読めない（0x{:08X}）: {}",
                                                                      static_cast<uint32_t>(image.error()), slot_key)});
                    }
                    texture_index = next_index();
                    texture_slots.emplace(slot_key, texture_index);
                    decoded.images.push_back(std::move(*image));
                }
            }
            decoded.material_textures.push_back(texture_index);
        }

        // MToon: マテリアルが使う埋め込みのテクスチャ。Shading Shift と法線だけ線形で読み、ほかは sRGB。
        if (!mtoon.empty())
        {
            decoded.srgb_textures.assign(source.textures.size(), 0);
            decoded.linear_textures.assign(source.textures.size(), 0);
            std::optional<TextureDecodeError> load_error;
            const auto load = [&](const Asset::MToonTextureRef& reference, bool linear) {
                if (load_error.has_value() || !reference.IsSet() ||
                    static_cast<size_t>(reference.texture) >= source.textures.size())
                {
                    return;
                }
                const size_t index = static_cast<size_t>(reference.texture);
                std::vector<uint32_t>& table = linear ? decoded.linear_textures : decoded.srgb_textures;
                const Asset::TextureRef& texture = source.textures[index];
                if (table[index] != 0 || texture.kind != Asset::TextureRef::Kind::Embedded)
                {
                    return;
                }
                auto image = Asset::ImportTextureFromMemory(texture.data, linear ? Asset::ColorSpace::Linear
                                                                                 : Asset::ColorSpace::Srgb);
                if (!image)
                {
                    load_error =
                        TextureDecodeError{.code = image.error(),
                                           .message = std::format("MToon のテクスチャを読めない（0x{:08X}）: #{}",
                                                                  static_cast<uint32_t>(image.error()), index)};
                    return;
                }
                table[index] = next_index();
                decoded.images.push_back(std::move(*image));
            };
            for (const Asset::MToonMaterialDesc& desc : mtoon)
            {
                load(desc.base_color_texture, false);
                load(desc.shade_multiply_texture, false);
                load(desc.shading_shift_texture, true);
                load(desc.emissive_texture, false);
                load(desc.matcap_texture, false);
                load(desc.rim_multiply_texture, false);
                load(desc.normal_texture, true);
            }
            if (load_error.has_value())
            {
                return std::unexpected(std::move(*load_error));
            }
        }
        return decoded;
    }

    ModelUploadJob::ModelUploadJob(ModelUploader& uploader_, const Asset::ModelData& model_,
                                   std::span<const Asset::MToonMaterialDesc> mtoon_, DecodedModelTextures textures)
        : uploader(uploader_), source(model_), mtoon(mtoon_), decoded(std::move(textures))
    {
        this->model.meshes.resize(this->source.meshes.size());
    }

    ModelUploadJob::~ModelUploadJob()
    {
        if (!this->is_taken)
        {
            this->ReleaseSent();
        }
    }

    void ModelUploadJob::ReleaseSent()
    {
        this->uploader.ReleaseBuffer(std::move(this->primitive.vertices));
        this->uploader.ReleaseBuffer(std::move(this->primitive.indices));
        this->uploader.ReleaseBuffer(std::move(this->primitive.skin));
        this->uploader.Release(std::move(this->model));
        this->model = {};
    }

    Result<bool> ModelUploadJob::Fail(HRESULT error)
    {
        this->ReleaseSent();
        return std::unexpected(error);
    }

    Result<bool> ModelUploadJob::Advance(UploadBudget& budget)
    {
        Check(!this->is_taken, "Take のあとに Advance を呼んだ");
        if (this->is_finished)
        {
            return true;
        }
        TextureUploader& textures = this->uploader.texture_uploader;

        // テクスチャ: 0 番は白。
        while (this->texture_cursor <= this->decoded.images.size())
        {
            const bool is_white = this->texture_cursor == 0;
            const Asset::TextureImage white = is_white ? MakeWhiteImage() : Asset::TextureImage{};
            const Asset::TextureImage& image = is_white ? white : this->decoded.images[this->texture_cursor - 1];
            if (!budget.TryTake(textures.GetStagingBytes(image)))
            {
                return false;
            }
            auto uploaded = textures.Upload(image, is_white ? UploadMethod::Auto : UploadMethod::Temporary);
            if (!uploaded)
            {
                return this->Fail(uploaded.error());
            }
            this->model.textures.push_back(std::move(*uploaded));
            if (!is_white)
            {
                // 送り終えた画素は要らない。大きいシーンで、復号した画像を作るまで持ち続けないため。
                this->decoded.images[this->texture_cursor - 1] = {};
            }
            ++this->texture_cursor;
        }

        // メッシュ。
        const auto send = [this, &budget](const void* data, uint64_t size_bytes,
                                          std::unique_ptr<Rhi::Buffer>& target) -> Result<bool> {
            if (!budget.TryTake(size_bytes))
            {
                return false;
            }
            auto buffer = this->uploader.CreateBuffer(data, size_bytes);
            if (!buffer)
            {
                return this->Fail(buffer.error());
            }
            target = std::move(*buffer);
            return true;
        };
        const uint32_t default_material = static_cast<uint32_t>(this->source.materials.size());
        while (this->mesh_cursor < this->source.meshes.size())
        {
            const std::vector<Asset::MeshPrimitive>& primitives = this->source.meshes[this->mesh_cursor].primitives;
            if (this->primitive_cursor >= primitives.size())
            {
                ++this->mesh_cursor;
                this->primitive_cursor = 0;
                continue;
            }
            const Asset::MeshPrimitive& from = primitives[this->primitive_cursor];
            if (from.vertices.empty() || from.indices.empty())
            {
                ++this->primitive_cursor;
                continue;
            }
            if (this->stage == BufferStage::Vertices)
            {
                const auto sent =
                    send(from.vertices.data(), from.vertices.size() * sizeof(Asset::Vertex), this->primitive.vertices);
                if (!sent || !*sent)
                {
                    return sent;
                }
                this->stage = BufferStage::Indices;
            }
            if (this->stage == BufferStage::Indices)
            {
                const auto sent =
                    send(from.indices.data(), from.indices.size() * sizeof(uint32_t), this->primitive.indices);
                if (!sent || !*sent)
                {
                    return sent;
                }
                this->stage = BufferStage::Skin;
            }
            if (from.skin_vertices.size() == from.vertices.size())
            {
                const auto sent = send(from.skin_vertices.data(), from.skin_vertices.size() * sizeof(Asset::SkinVertex),
                                       this->primitive.skin);
                if (!sent || !*sent)
                {
                    return sent;
                }
            }
            this->primitive.index_count = static_cast<uint32_t>(from.indices.size());
            this->primitive.vertex_count = static_cast<uint32_t>(from.vertices.size());
            this->primitive.material = from.material < this->source.materials.size() ? from.material : default_material;
            this->primitive.upload_id = next_upload_id.fetch_add(1, std::memory_order_relaxed);
            this->model.meshes[this->mesh_cursor].primitives.push_back(std::move(this->primitive));
            this->primitive = {};
            this->stage = BufferStage::Vertices;
            ++this->primitive_cursor;
        }

        this->Finish();
        return true;
    }

    void ModelUploadJob::Finish()
    {
        for (size_t index = 0; index < this->source.materials.size(); ++index)
        {
            const Asset::MaterialData& material = this->source.materials[index];
            this->model.materials.push_back({.base_color_factor = material.base_color_factor,
                                             .texture = this->decoded.material_textures[index],
                                             .double_sided = material.double_sided});
        }
        // マテリアルの無いプリミティブ用の既定。
        this->model.materials.push_back(GpuMaterial{});

        if (!this->mtoon.empty())
        {
            // ModelData::textures の番号から bindless の番号への表。
            const uint32_t white_index = this->model.textures[0].GetSrvIndex();
            const auto make_table = [this](const std::vector<uint32_t>& indices) {
                std::vector<uint32_t> table;
                table.reserve(indices.size());
                for (const uint32_t index : indices)
                {
                    table.push_back(this->model.textures[index].GetSrvIndex());
                }
                return table;
            };
            const std::vector<uint32_t> table_srgb = make_table(this->decoded.srgb_textures);
            const std::vector<uint32_t> table_linear = make_table(this->decoded.linear_textures);
            for (const Asset::MToonMaterialDesc& desc : this->mtoon)
            {
                MToonMaterialGpu gpu = MakeMToonMaterial(desc, table_srgb, white_index);
                if (desc.shading_shift_texture.IsSet() &&
                    static_cast<size_t>(desc.shading_shift_texture.texture) < table_linear.size())
                {
                    gpu.shading_shift_texture.index =
                        table_linear[static_cast<size_t>(desc.shading_shift_texture.texture)];
                }
                if (desc.normal_texture.IsSet() &&
                    static_cast<size_t>(desc.normal_texture.texture) < table_linear.size())
                {
                    gpu.normal_texture.index = table_linear[static_cast<size_t>(desc.normal_texture.texture)];
                }
                // MatCap のテクスチャが無いときは、MatCap を足さない（係数だけの白を足さない）。
                if (!desc.matcap_texture.IsSet())
                {
                    gpu.matcap = {0, 0, 0};
                }
                this->model.mtoon_materials.push_back(gpu);
            }
        }

        // メッシュを指すノードごとの描画。
        const std::vector<Matrix4x4> world = this->source.ComputeWorldMatrices();
        for (size_t node = 0; node < this->source.nodes.size(); ++node)
        {
            const int32_t mesh = this->source.nodes[node].mesh;
            if (mesh >= 0 && static_cast<size_t>(mesh) < this->model.meshes.size())
            {
                this->model.draws.push_back({.world = world[node], .mesh = static_cast<uint32_t>(mesh)});
            }
        }
        this->model.bounds = this->source.ComputeBounds();
        this->is_finished = true;
    }

    GpuModel ModelUploadJob::Take()
    {
        Check(this->is_finished && !this->is_taken, "送り終える前か、2 回目の Take");
        this->is_taken = true;
        return std::move(this->model);
    }
}

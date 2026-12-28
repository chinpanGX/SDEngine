#include "pch.h"

#include "Asset/GltfImporter.h"

#include "Asset/GltfInternal.h"

#include <cmath>
#include <cstdlib>
#include <fstream>

// cgltf の実装は、この .cpp で 1 回だけ作る（GltfInternal.h が先に宣言の部分を読む。実装の部分は二重に読めない）。
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#include "Core/Log.h"
#include "Core/StringConversion.h"

namespace SDEngine::Asset
{
    namespace
    {
        // cgltf の標準の読み込みは fopen（ANSI のパス）なので、UTF-8 のパスを wide に直して読む。
        cgltf_result ReadFile(const cgltf_memory_options*, const cgltf_file_options*, const char* path,
                              cgltf_size* size, void** data)
        {
            std::ifstream stream(std::filesystem::path(ToWide(path)), std::ios::binary | std::ios::ate);
            if (!stream.good())
            {
                return cgltf_result_file_not_found;
            }
            const std::streamsize length = stream.tellg();
            if (length < 0)
            {
                return cgltf_result_io_error;
            }
            stream.seekg(0);
            void* memory = std::malloc(static_cast<size_t>(length) == 0 ? 1 : static_cast<size_t>(length));
            if (memory == nullptr)
            {
                return cgltf_result_out_of_memory;
            }
            if (length > 0 && !stream.read(static_cast<char*>(memory), length))
            {
                std::free(memory);
                return cgltf_result_io_error;
            }
            *size = static_cast<cgltf_size>(length);
            *data = memory;
            return cgltf_result_success;
        }

        void ReleaseFile(const cgltf_memory_options*, const cgltf_file_options*, void* data)
        {
            std::free(data);
        }

        HRESULT ToHresult(cgltf_result result)
        {
            switch (result)
            {
            case cgltf_result_success:
                return S_OK;
            case cgltf_result_file_not_found:
                return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
            case cgltf_result_out_of_memory:
                return E_OUTOFMEMORY;
            case cgltf_result_io_error:
                return HRESULT_FROM_WIN32(ERROR_READ_FAULT);
            default:
                return HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
            }
        }

        constexpr float kGltfIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

        const cgltf_accessor* FindAttribute(const cgltf_primitive& primitive, cgltf_attribute_type type)
        {
            for (cgltf_size i = 0; i < primitive.attributes_count; ++i)
            {
                const cgltf_attribute& attribute = primitive.attributes[i];
                if (attribute.type == type && attribute.index == 0)
                {
                    return attribute.data;
                }
            }
            return nullptr;
        }

        // 面の法線の和を頂点ごとに足して正規化する。左手系の時計回りの表に対する法線（cross(e1, e2)）。
        void GenerateNormals(MeshPrimitive& primitive)
        {
            for (Vertex& vertex : primitive.vertices)
            {
                vertex.normal = {0, 0, 0};
            }
            for (size_t i = 0; i + 2 < primitive.indices.size(); i += 3)
            {
                Vertex& a = primitive.vertices[primitive.indices[i]];
                Vertex& b = primitive.vertices[primitive.indices[i + 1]];
                Vertex& c = primitive.vertices[primitive.indices[i + 2]];
                const Float3 e1 = {b.position.x - a.position.x, b.position.y - a.position.y,
                                   b.position.z - a.position.z};
                const Float3 e2 = {c.position.x - a.position.x, c.position.y - a.position.y,
                                   c.position.z - a.position.z};
                const Float3 n = {e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
                for (Vertex* vertex : {&a, &b, &c})
                {
                    vertex->normal.x += n.x;
                    vertex->normal.y += n.y;
                    vertex->normal.z += n.z;
                }
            }
            for (Vertex& vertex : primitive.vertices)
            {
                const float length = std::sqrt(vertex.normal.x * vertex.normal.x + vertex.normal.y * vertex.normal.y +
                                               vertex.normal.z * vertex.normal.z);
                if (length > 0)
                {
                    vertex.normal = {vertex.normal.x / length, vertex.normal.y / length, vertex.normal.z / length};
                }
                else
                {
                    vertex.normal = {0, 1, 0};
                }
            }
        }

        // JOINTS_0 / WEIGHTS_0 を skin_vertices に読む。重みの和が 1 でない頂点は、和で割って 1 にする（和が 0 なら
        // 先頭のボーンに 1）。どちらかが無い、または頂点の数が合わないときは、スキニングしない（空のまま）。
        // 値を読めないとき（sparse のアクセサなど）は、空のままにして偽を返す。
        [[nodiscard]] bool ReadSkinVertices(const cgltf_primitive& source, size_t vertex_count,
                                            MeshPrimitive& primitive)
        {
            const cgltf_accessor* joints = FindAttribute(source, cgltf_attribute_type_joints);
            const cgltf_accessor* weights = FindAttribute(source, cgltf_attribute_type_weights);
            if (joints == nullptr || weights == nullptr || joints->count != vertex_count ||
                weights->count != vertex_count)
            {
                return true;
            }
            std::vector<cgltf_uint> joint_values(vertex_count * 4);
            std::vector<float> weight_values(vertex_count * 4);
            // cgltf_accessor_unpack_indices は、要素ごとに先頭の成分 1 つしか読まない（SCALAR 用）。
            // VEC4 の JOINTS_0 に使うと、2 番目以降の番号が欠ける。そのため、要素ごとに 4 成分を読む。
            for (size_t i = 0; i < vertex_count; ++i)
            {
                if (!cgltf_accessor_read_uint(joints, i, joint_values.data() + i * 4, 4))
                {
                    return false;
                }
            }
            if (cgltf_accessor_unpack_floats(weights, weight_values.data(), weight_values.size()) !=
                weight_values.size())
            {
                return false;
            }
            primitive.skin_vertices.resize(vertex_count);
            for (size_t i = 0; i < vertex_count; ++i)
            {
                SkinVertex& vertex = primitive.skin_vertices[i];
                float sum = 0;
                for (size_t k = 0; k < 4; ++k)
                {
                    vertex.joints[k] = static_cast<uint16_t>(joint_values[i * 4 + k]);
                    vertex.weights[k] = weight_values[i * 4 + k];
                    sum += vertex.weights[k];
                }
                if (sum > 0)
                {
                    for (float& weight : vertex.weights)
                    {
                        weight /= sum;
                    }
                }
                else
                {
                    vertex.weights[0] = 1;
                }
            }
            return true;
        }

        // is_skin_readable には、スキンの値を読めなかったときだけ偽を書く。
        bool ReadPrimitive(const cgltf_primitive& source, const cgltf_data& data, MeshPrimitive& primitive,
                           bool& is_skin_readable)
        {
            if (source.type != cgltf_primitive_type_triangles)
            {
                return false;
            }
            const cgltf_accessor* positions = FindAttribute(source, cgltf_attribute_type_position);
            if (positions == nullptr || positions->count == 0)
            {
                return false;
            }
            const cgltf_accessor* normals = FindAttribute(source, cgltf_attribute_type_normal);
            const cgltf_accessor* uvs = FindAttribute(source, cgltf_attribute_type_texcoord);

            const size_t vertex_count = positions->count;
            std::vector<float> position_values(vertex_count * 3);
            cgltf_accessor_unpack_floats(positions, position_values.data(), position_values.size());
            std::vector<float> normal_values;
            if (normals != nullptr && normals->count == vertex_count)
            {
                normal_values.resize(vertex_count * 3);
                cgltf_accessor_unpack_floats(normals, normal_values.data(), normal_values.size());
            }
            std::vector<float> uv_values;
            if (uvs != nullptr && uvs->count == vertex_count)
            {
                uv_values.resize(vertex_count * 2);
                cgltf_accessor_unpack_floats(uvs, uv_values.data(), uv_values.size());
            }

            primitive.vertices.resize(vertex_count);
            for (size_t i = 0; i < vertex_count; ++i)
            {
                // 右手系から左手系へ: Z を反転する。
                Vertex& vertex = primitive.vertices[i];
                vertex.position = {position_values[i * 3], position_values[i * 3 + 1], -position_values[i * 3 + 2]};
                if (!normal_values.empty())
                {
                    vertex.normal = {normal_values[i * 3], normal_values[i * 3 + 1], -normal_values[i * 3 + 2]};
                }
                if (!uv_values.empty())
                {
                    vertex.uv = {uv_values[i * 2], uv_values[i * 2 + 1]};
                }
            }

            const size_t index_count = source.indices != nullptr ? source.indices->count : vertex_count;
            primitive.indices.resize(index_count - index_count % 3);
            for (size_t i = 0; i < primitive.indices.size(); ++i)
            {
                primitive.indices[i] =
                    static_cast<uint32_t>(source.indices != nullptr ? cgltf_accessor_read_index(source.indices, i) : i);
            }
            // 巻き順も反転する（2 つ目と 3 つ目を入れ替える）。
            for (size_t i = 0; i + 2 < primitive.indices.size(); i += 3)
            {
                std::swap(primitive.indices[i + 1], primitive.indices[i + 2]);
            }
            if (!ReadSkinVertices(source, vertex_count, primitive))
            {
                is_skin_readable = false;
            }
            if (normal_values.empty())
            {
                GenerateNormals(primitive);
            }
            primitive.material =
                source.material != nullptr ? static_cast<uint32_t>(source.material - data.materials) : NO_MATERIAL;
            return true;
        }

        std::string NameOf(const char* name)
        {
            return name != nullptr ? std::string(name) : std::string();
        }

        // glTF の image 1 つを、外部のファイルか、bufferView の埋め込みの画像として読む。
        // data: URI は、ここでは扱わない（読めないテクスチャ、Kind::None にする）。
        TextureRef ReadImage(const cgltf_image& source, const std::filesystem::path& directory)
        {
            TextureRef texture;
            texture.name = NameOf(source.name);
            if (source.buffer_view != nullptr && source.buffer_view->buffer != nullptr &&
                source.buffer_view->buffer->data != nullptr)
            {
                const auto* bytes =
                    static_cast<const std::byte*>(source.buffer_view->buffer->data) + source.buffer_view->offset;
                texture.kind = TextureRef::Kind::Embedded;
                texture.data.assign(bytes, bytes + source.buffer_view->size);
            }
            else if (source.uri != nullptr && !std::string_view(source.uri).starts_with("data:"))
            {
                std::string uri = source.uri;
                uri.resize(cgltf_decode_uri(uri.data()));
                const std::filesystem::path full = directory / std::filesystem::path(ToWide(uri));
                texture.kind = TextureRef::Kind::External;
                texture.path = ToUtf8(full.generic_wstring());
            }
            return texture;
        }

        MaterialData ReadMaterial(const cgltf_material& source, const cgltf_data& data,
                                  const std::vector<TextureRef>& textures)
        {
            MaterialData material;
            material.name = NameOf(source.name);
            material.double_sided = source.double_sided != 0;
            if (source.has_pbr_metallic_roughness)
            {
                const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
                material.base_color_factor = {pbr.base_color_factor[0], pbr.base_color_factor[1],
                                              pbr.base_color_factor[2], pbr.base_color_factor[3]};
                const cgltf_texture* texture = pbr.base_color_texture.texture;
                if (texture != nullptr && texture->image != nullptr)
                {
                    const size_t image = static_cast<size_t>(texture->image - data.images);
                    if (textures[image].kind != TextureRef::Kind::None)
                    {
                        material.base_color_texture = static_cast<int32_t>(image);
                        if (textures[image].kind == TextureRef::Kind::External)
                        {
                            material.base_color_texture_path = textures[image].path;
                        }
                    }
                }
            }
            return material;
        }

        NodeData ReadNode(const cgltf_node& source, const cgltf_data& data)
        {
            NodeData node;
            node.name = NameOf(source.name);
            node.parent = source.parent != nullptr ? static_cast<int32_t>(source.parent - data.nodes) : -1;
            node.mesh = source.mesh != nullptr ? static_cast<int32_t>(source.mesh - data.meshes) : -1;
            node.skin = source.skin != nullptr ? static_cast<int32_t>(source.skin - data.skins) : -1;
            if (source.has_matrix)
            {
                node.local = FromGltfMatrix(source.matrix);
                DecomposeMatrix(node.local, node.translation, node.rotation, node.scale);
            }
            else
            {
                const Float3 translation =
                    source.has_translation ? Float3{source.translation[0], source.translation[1], source.translation[2]}
                                           : Float3{0, 0, 0};
                const Float4 rotation = source.has_rotation ? Float4{source.rotation[0], source.rotation[1],
                                                                     source.rotation[2], source.rotation[3]}
                                                            : Float4{0, 0, 0, 1};
                const Float3 scale =
                    source.has_scale ? Float3{source.scale[0], source.scale[1], source.scale[2]} : Float3{1, 1, 1};
                node.local = FromGltfTrs(translation, rotation, scale);
                // 右手系から左手系へ: 移動の Z を反転し、回転は X と Y の成分を反転する。
                node.translation = {translation.x, translation.y, -translation.z};
                node.rotation = {-rotation.x, -rotation.y, rotation.z, rotation.w};
                node.scale = scale;
            }
            return node;
        }
    }

    Result<ParsedGltf> ParseGltfFile(std::string_view path)
    {
        cgltf_options options = {};
        options.file.read = &ReadFile;
        options.file.release = &ReleaseFile;
        const std::string path_text(path);

        cgltf_data* raw = nullptr;
        cgltf_result result = cgltf_parse_file(&options, path_text.c_str(), &raw);
        ParsedGltf parsed(raw);
        if (result == cgltf_result_success)
        {
            result = cgltf_load_buffers(&options, raw, path_text.c_str());
        }
        if (result == cgltf_result_success)
        {
            result = cgltf_validate(raw);
        }
        if (result != cgltf_result_success)
        {
            LogError(std::format("glTF を読めない（cgltf の結果 {}）: {}", static_cast<int>(result), path));
            return std::unexpected(ToHresult(result));
        }
        return parsed;
    }

    Result<ParsedGltf> ParseGltfMemory(std::span<const std::byte> bytes)
    {
        cgltf_options options = {};
        cgltf_data* raw = nullptr;
        cgltf_result result = cgltf_parse(&options, bytes.data(), static_cast<cgltf_size>(bytes.size()), &raw);
        ParsedGltf parsed(raw);
        if (result == cgltf_result_success)
        {
            result = cgltf_load_buffers(&options, raw, nullptr);
        }
        if (result == cgltf_result_success)
        {
            result = cgltf_validate(raw);
        }
        if (result != cgltf_result_success)
        {
            LogError(std::format("glTF（メモリ上）を読めない（cgltf の結果 {}）", static_cast<int>(result)));
            return std::unexpected(ToHresult(result));
        }
        return parsed;
    }

    ModelData BuildModelData(const cgltf_data& data, const std::filesystem::path& directory,
                             std::string_view source_name)
    {
        ModelData model;
        model.textures.reserve(data.images_count);
        for (cgltf_size i = 0; i < data.images_count; ++i)
        {
            model.textures.push_back(ReadImage(data.images[i], directory));
        }
        model.materials.reserve(data.materials_count);
        for (cgltf_size i = 0; i < data.materials_count; ++i)
        {
            model.materials.push_back(ReadMaterial(data.materials[i], data, model.textures));
        }
        model.meshes.resize(data.meshes_count);
        for (cgltf_size i = 0; i < data.meshes_count; ++i)
        {
            const cgltf_mesh& mesh = data.meshes[i];
            model.meshes[i].name = NameOf(mesh.name);
            bool is_skin_readable = true;
            for (cgltf_size j = 0; j < mesh.primitives_count; ++j)
            {
                MeshPrimitive primitive;
                if (ReadPrimitive(mesh.primitives[j], data, primitive, is_skin_readable))
                {
                    model.meshes[i].primitives.push_back(std::move(primitive));
                }
            }
            if (!is_skin_readable)
            {
                // 一部のプリミティブだけにスキンが残ると、同じメッシュの中で動く所と動かない所ができる。
                for (MeshPrimitive& primitive : model.meshes[i].primitives)
                {
                    primitive.skin_vertices.clear();
                }
                LogError(std::format("glTF のスキンの値（JOINTS_0 / "
                                     "WEIGHTS_0）を読めないので、スキニングしない（メッシュ {} \"{}\"）: {}",
                                     i, model.meshes[i].name, source_name));
            }
        }
        model.nodes.reserve(data.nodes_count);
        for (cgltf_size i = 0; i < data.nodes_count; ++i)
        {
            model.nodes.push_back(ReadNode(data.nodes[i], data));
        }
        model.skins.resize(data.skins_count);
        for (cgltf_size i = 0; i < data.skins_count; ++i)
        {
            const cgltf_skin& skin = data.skins[i];
            SkinData& result = model.skins[i];
            for (cgltf_size j = 0; j < skin.joints_count; ++j)
            {
                result.joints.push_back(static_cast<int32_t>(skin.joints[j] - data.nodes));
            }
            // inverseBindMatrices が無いときは単位行列（glTF の既定）。Z の反転は FromGltfMatrix が S * M * S
            // でかける。
            result.inverse_bind_matrices.assign(skin.joints_count, FromGltfMatrix(kGltfIdentity));
            if (skin.inverse_bind_matrices != nullptr && skin.inverse_bind_matrices->count == skin.joints_count)
            {
                for (cgltf_size j = 0; j < skin.joints_count; ++j)
                {
                    float values[16];
                    cgltf_accessor_read_float(skin.inverse_bind_matrices, j, values, 16);
                    result.inverse_bind_matrices[j] = FromGltfMatrix(values);
                }
            }
        }
        return model;
    }

    Result<ModelData> ImportGltf(std::string_view path)
    {
        Result<ParsedGltf> parsed = ParseGltfFile(path);
        if (!parsed)
        {
            return std::unexpected(parsed.error());
        }
        return BuildModelData(parsed->Get(), std::filesystem::path(ToWide(path)).parent_path(), path);
    }
}

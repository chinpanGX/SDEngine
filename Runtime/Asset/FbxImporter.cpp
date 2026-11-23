#include "pch.h"

#include "Asset/FbxImporter.h"

#include <meshoptimizer.h>
#include <ufbx.h>

#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Core/TerminateHandler.h"

namespace SDEngine::Asset
{
    namespace
    {
        struct LoadedScene
        {
            ufbx_scene* scene = nullptr;
            LoadedScene() = default;
            LoadedScene(const LoadedScene&) = delete;
            LoadedScene& operator=(const LoadedScene&) = delete;
            ~LoadedScene()
            {
                if (this->scene != nullptr)
                {
                    ufbx_free_scene(this->scene);
                }
            }
        };

        std::string NameOf(const ufbx_string& name)
        {
            return std::string(name.data, name.length);
        }

        bool FileExists(const std::filesystem::path& path)
        {
            std::error_code error;
            return std::filesystem::is_regular_file(path, error);
        }

        // パスの最後の要素。FBX は、別の PC の絶対パス（C:\...）を持つことがあるので、/ と \ の両方で区切る。
        std::string BaseName(std::string_view path)
        {
            const size_t separator = path.find_last_of("/\\");
            return std::string(separator == std::string_view::npos ? path : path.substr(separator + 1));
        }

        // FBX の中のテクスチャの場所を、実在するファイルに直す。順番: ufbx が FBX からの相対で解いたパス、
        // FBX と同じフォルダの同名のファイル、FBX に書かれた絶対パス。どれも無ければ、同じフォルダの同名のパス
        // （読むときにエラーになる）。
        std::string ResolveTexturePath(const ufbx_texture& texture, const std::filesystem::path& directory)
        {
            const auto exists_at = [](const std::string& utf8) {
                return !utf8.empty() && FileExists(std::filesystem::path(ToWide(utf8)));
            };
            const std::string resolved = NameOf(texture.filename);
            std::string name = BaseName(NameOf(texture.relative_filename));
            if (name.empty())
            {
                name = BaseName(resolved);
            }
            const std::filesystem::path beside = directory / std::filesystem::path(ToWide(name));
            if (FileExists(beside))
            {
                return ToUtf8(beside.generic_wstring());
            }
            for (const std::string& candidate : {resolved, NameOf(texture.absolute_filename)})
            {
                if (exists_at(candidate))
                {
                    return ToUtf8(std::filesystem::path(ToWide(candidate)).generic_wstring());
                }
            }
            return ToUtf8(beside.generic_wstring());
        }

        TextureRef ReadTexture(const ufbx_texture& source, const std::filesystem::path& directory)
        {
            TextureRef texture;
            texture.name = NameOf(source.name);
            if (source.type != UFBX_TEXTURE_FILE)
            {
                return texture;
            }
            if (source.content.size > 0)
            {
                const auto* bytes = static_cast<const std::byte*>(source.content.data);
                texture.kind = TextureRef::Kind::Embedded;
                texture.data.assign(bytes, bytes + source.content.size);
            }
            else if (source.filename.length > 0 || source.relative_filename.length > 0)
            {
                texture.kind = TextureRef::Kind::External;
                texture.path = ResolveTexturePath(source, directory);
            }
            return texture;
        }

        MaterialData ReadMaterial(const ufbx_material& source, const std::vector<TextureRef>& textures)
        {
            MaterialData material;
            material.name = NameOf(source.name);
            // 拡散色と拡散テクスチャが、ベースカラーに入る（ufbx の pbr.base_color は、FBX の Diffuse から作られる）。
            const ufbx_material_map& base_color = source.pbr.base_color;
            const ufbx_texture* texture = base_color.texture_enabled ? base_color.texture : nullptr;
            if (texture != nullptr && textures[texture->typed_id].kind != TextureRef::Kind::None)
            {
                material.base_color_texture = static_cast<int32_t>(texture->typed_id);
                if (textures[texture->typed_id].kind == TextureRef::Kind::External)
                {
                    material.base_color_texture_path = textures[texture->typed_id].path;
                }
                // テクスチャがあるときの拡散色は、色合わせの係数にしない。Blender などの出力は、テクスチャを使っても
                // 拡散色に既定値（0.8）を書き、glTF 版（係数 1）と見た目が変わるため。
            }
            else if (base_color.has_value)
            {
                material.base_color_factor = {static_cast<float>(base_color.value_vec4.x),
                                              static_cast<float>(base_color.value_vec4.y),
                                              static_cast<float>(base_color.value_vec4.z), 1.0f};
            }
            return material;
        }

        // 1 つのマテリアルの三角形を、角ごとに頂点を作ってから、同じ頂点をまとめる。
        MeshPrimitive BuildPrimitive(const ufbx_mesh& mesh, const ufbx_mesh_part& part, uint32_t material)
        {
            std::vector<Vertex> corners;
            std::vector<uint32_t> triangle_corners(mesh.max_face_triangles * 3);
            for (const uint32_t face_index : std::span(part.face_indices.data, part.face_indices.count))
            {
                const ufbx_face face = mesh.faces.data[face_index];
                if (face.num_indices < 3)
                {
                    continue;
                }
                const uint32_t triangles =
                    ufbx_triangulate_face(triangle_corners.data(), triangle_corners.size(), &mesh, face);
                for (uint32_t i = 0; i < triangles * 3; ++i)
                {
                    const uint32_t corner = triangle_corners[i];
                    Vertex vertex;
                    const ufbx_vec3 position = ufbx_get_vertex_vec3(&mesh.vertex_position, corner);
                    vertex.position = {static_cast<float>(position.x), static_cast<float>(position.y),
                                       static_cast<float>(position.z)};
                    if (mesh.vertex_normal.exists)
                    {
                        const ufbx_vec3 normal = ufbx_get_vertex_vec3(&mesh.vertex_normal, corner);
                        vertex.normal = {static_cast<float>(normal.x), static_cast<float>(normal.y),
                                         static_cast<float>(normal.z)};
                    }
                    else
                    {
                        vertex.normal = {0, 1, 0};
                    }
                    if (mesh.vertex_uv.exists)
                    {
                        const ufbx_vec2 uv = ufbx_get_vertex_vec2(&mesh.vertex_uv, corner);
                        vertex.uv = {static_cast<float>(uv.x), 1.0f - static_cast<float>(uv.y)};
                    }
                    corners.push_back(vertex);
                }
            }

            MeshPrimitive primitive;
            primitive.material = material;
            if (corners.empty())
            {
                return primitive;
            }
            std::vector<unsigned int> remap(corners.size());
            const size_t unique = meshopt_generateVertexRemap(remap.data(), nullptr, corners.size(), corners.data(),
                                                              corners.size(), sizeof(Vertex));
            primitive.vertices.resize(unique);
            meshopt_remapVertexBuffer(primitive.vertices.data(), corners.data(), corners.size(), sizeof(Vertex),
                                      remap.data());
            primitive.indices.assign(remap.begin(), remap.end());
            return primitive;
        }

        Matrix4x4 ToMatrix(const ufbx_matrix& matrix)
        {
            // ufbx は列ベクトル（cols[3] が移動）。このエンジンは行ベクトルで、行 i が基底ベクトル i。
            Matrix4x4 result;
            for (int row = 0; row < 4; ++row)
            {
                result.m[row][0] = static_cast<float>(matrix.cols[row].x);
                result.m[row][1] = static_cast<float>(matrix.cols[row].y);
                result.m[row][2] = static_cast<float>(matrix.cols[row].z);
                result.m[row][3] = row == 3 ? 1.0f : 0.0f;
            }
            return result;
        }

        Result<ModelData> ImportFbxScene(std::string_view path)
        {
            ufbx_load_opts options = {};
            // 左手系・Y-up・メートルにそろえる（D-CNV-01）。軸の向きの反転は、ジオメトリを鏡映し、巻き順も反転する。
            options.target_axes = ufbx_axes_left_handed_y_up;
            options.target_unit_meters = 1;
            options.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
            options.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_MODIFY_GEOMETRY;
            options.handedness_conversion_axis = UFBX_MIRROR_AXIS_Z;
            options.generate_missing_normals = true;

            LoadedScene loaded;
            ufbx_error error;
            loaded.scene = ufbx_load_file_len(path.data(), path.size(), &options, &error);
            if (loaded.scene == nullptr)
            {
                char description[512];
                ufbx_format_error(description, sizeof(description), &error);
                LogError(std::format("FBX を読めない: {}: {}", path, description));
                return std::unexpected(error.type == UFBX_ERROR_FILE_NOT_FOUND
                                           ? HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
                                           : HRESULT_FROM_WIN32(ERROR_BAD_FORMAT));
            }
            const ufbx_scene& scene = *loaded.scene;
            const std::filesystem::path directory = std::filesystem::path(ToWide(path)).parent_path();

            ModelData model;
            model.textures.reserve(scene.textures.count);
            for (const ufbx_texture* texture : std::span(scene.textures.data, scene.textures.count))
            {
                model.textures.push_back(ReadTexture(*texture, directory));
            }
            model.materials.reserve(scene.materials.count);
            for (const ufbx_material* material : std::span(scene.materials.data, scene.materials.count))
            {
                model.materials.push_back(ReadMaterial(*material, model.textures));
            }

            model.meshes.resize(scene.meshes.count);
            for (size_t i = 0; i < scene.meshes.count; ++i)
            {
                const ufbx_mesh& mesh = *scene.meshes.data[i];
                model.meshes[i].name = NameOf(mesh.name);
                for (const ufbx_mesh_part& part : std::span(mesh.material_parts.data, mesh.material_parts.count))
                {
                    if (part.num_triangles == 0)
                    {
                        continue;
                    }
                    const uint32_t material =
                        part.index < mesh.materials.count ? mesh.materials.data[part.index]->typed_id : NO_MATERIAL;
                    MeshPrimitive primitive = BuildPrimitive(mesh, part, material);
                    if (!primitive.indices.empty())
                    {
                        model.meshes[i].primitives.push_back(std::move(primitive));
                    }
                }
            }

            // ノード。ufbx の根のノード（名前の無い、シーンの根）は、ModelData には入れない。
            std::vector<int32_t> node_index(scene.nodes.count, -1);
            for (size_t i = 0; i < scene.nodes.count; ++i)
            {
                if (scene.nodes.data[i] != scene.root_node)
                {
                    node_index[i] = static_cast<int32_t>(model.nodes.size());
                    model.nodes.emplace_back();
                }
            }
            for (size_t i = 0; i < scene.nodes.count; ++i)
            {
                const ufbx_node& source = *scene.nodes.data[i];
                if (node_index[i] < 0)
                {
                    continue;
                }
                NodeData& node = model.nodes[static_cast<size_t>(node_index[i])];
                node.name = NameOf(source.name);
                node.parent = source.parent != nullptr ? node_index[source.parent->typed_id] : -1;
                node.mesh = source.mesh != nullptr ? static_cast<int32_t>(source.mesh->typed_id) : -1;
                node.local = ToMatrix(source.node_to_parent);
                DecomposeMatrix(node.local, node.translation, node.rotation, node.scale);
            }
            return model;
        }
    }

    Result<ModelData> ImportFbx(std::string_view path)
    {
        try
        {
            return ImportFbxScene(path);
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            LogError(
                std::format("FBX を読むときに例外が出た: {}: {}", path, DescribeException(std::current_exception())));
            return std::unexpected(E_FAIL);
        }
    }
}

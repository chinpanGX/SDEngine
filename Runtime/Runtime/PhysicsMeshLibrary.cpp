#include "Runtime/PhysicsMeshLibrary.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "Asset/BuiltinAssets.h"
#include "Core/Log.h"
#include "Runtime/ModelFile.h"
#include "Runtime/ModelLibrary.h"

namespace SDEngine
{
    namespace
    {
        // 回した物の行列から取った拡大は、丸めでわずかに違う。物理の形を比べる許容と同じ値。
        constexpr float SCALE_TOLERANCE = 1.0e-5f;

        bool IsSameScale(const Vector3& a, const Vector3& b)
        {
            const float extent = std::max({std::abs(a.x), std::abs(a.y), std::abs(a.z)});
            const float limit = SCALE_TOLERANCE * extent;
            // 数でない値は、どれとも同じにならない。
            return std::abs(a.x - b.x) <= limit && std::abs(a.y - b.y) <= limit && std::abs(a.z - b.z) <= limit;
        }

        bool EndsWith(std::string_view text, std::string_view tail)
        {
            return text.size() >= tail.size() && text.substr(text.size() - tail.size()) == tail;
        }

        const PhysicsMeshLibrary::Geometry* FindGeometry(const PhysicsMeshLibrary::Geometries* geometries,
                                                         int64_t file_id)
        {
            if (geometries == nullptr)
            {
                return nullptr;
            }
            const auto found = std::ranges::find(*geometries, file_id, &PhysicsMeshLibrary::Geometry::file_id);
            return found != geometries->end() ? &*found : nullptr;
        }
    }

    PhysicsMeshLibrary::PhysicsMeshLibrary(const Asset::AssetRegistry& registry_, std::filesystem::path project_root_)
        : registry(registry_), project_root(std::move(project_root_))
    {
        Scene::SetPhysicsMeshProvider(this);
    }

    PhysicsMeshLibrary::~PhysicsMeshLibrary()
    {
        if (Scene::GetPhysicsMeshProvider() == this)
        {
            Scene::SetPhysicsMeshProvider(nullptr);
        }
    }

    Result<void> PhysicsMeshLibrary::StartWatching()
    {
        auto created = FileWatcher::Create(this->project_root / "Assets");
        if (!created)
        {
            return std::unexpected(created.error());
        }
        this->watcher = std::move(*created);
        return {};
    }

    void PhysicsMeshLibrary::SetModels(const ModelLibrary* models_) noexcept
    {
        this->render_models = models_;
    }

    bool PhysicsMeshLibrary::Update()
    {
        this->changed_keys.clear();
        if (this->watcher)
        {
            // 消えた知らせは使わない。移している途中で、形が消えるため。
            for (const std::string& path : this->watcher->TakeChangedPaths())
            {
                this->changed_keys.push_back(NormalizePathKey(path));
                if (std::ranges::find(this->stale_keys, this->changed_keys.back()) == this->stale_keys.end())
                {
                    this->stale_keys.push_back(this->changed_keys.back());
                }
            }
        }
        bool is_changed = false;
        for (auto& [guid, model] : this->models)
        {
            if (!model.is_builtin)
            {
                is_changed = this->Refresh(model, IsFileChanged(model, this->changed_keys)) || is_changed;
            }
            for (Request& request : model.requests)
            {
                for (std::vector<Shape>& shapes : request.shapes)
                {
                    // 体が持っている形は残す。同じ拡大をまた引いたときに、同じ形を返すため。
                    const auto unused = std::ranges::remove_if(shapes, [](const Shape& shape) {
                        return !shape.is_used && !shape.is_unclaimed && shape.shape.use_count() == 1;
                    });
                    is_changed = !unused.empty() || is_changed;
                    shapes.erase(unused.begin(), unused.end());
                    for (Shape& shape : shapes)
                    {
                        shape.is_used = false;
                    }
                }
            }
        }
        return is_changed;
    }

    PhysicsMeshLibrary::Model& PhysicsMeshLibrary::GetModel(const Guid& guid,
                                                            std::shared_ptr<const Geometries> prepared)
    {
        const auto [found, is_new] = this->models.try_emplace(guid);
        Model& model = found->second;
        if (!is_new)
        {
            return model;
        }
        model.guid = Asset::AssetGuid(guid);
        if (model.guid == Asset::BuiltinAssets::GetGuid())
        {
            model.is_builtin = true;
            model.is_loaded = true;
            std::vector<int64_t> file_ids;
            for (const Asset::BuiltinAssetInfo& info : Asset::BuiltinAssets::GetAssets())
            {
                if (info.kind == Asset::BuiltinAssetKind::Mesh)
                {
                    file_ids.push_back(info.file_id);
                }
            }
            model.geometries = MakeGeometries(Asset::BuiltinAssets::CreateModelData(), file_ids);
            return model;
        }
        static_cast<void>(this->Refresh(model, false, std::move(prepared)));
        if (model.registry_path.empty())
        {
            LogWarning("Physics", std::format("Mesh Collider のメッシュを引けない（形が無い）: {}", guid.ToString()));
            model.is_warned = true;
        }
        return model;
    }

    PhysicsMeshLibrary::Request& PhysicsMeshLibrary::GetRequest(Model& model, int64_t file_id)
    {
        const auto request = std::ranges::find(model.requests, file_id, &Request::file_id);
        return request != model.requests.end() ? *request : model.requests.emplace_back(Request{.file_id = file_id});
    }

    PhysicsMeshLibrary::Shape* PhysicsMeshLibrary::FindShape(Request& request, bool is_convex, const Vector3& scale)
    {
        std::vector<Shape>& shapes = request.shapes[is_convex ? 1 : 0];
        const auto found =
            std::ranges::find_if(shapes, [&](const Shape& shape) { return IsSameScale(shape.scale, scale); });
        return found != shapes.end() ? &*found : nullptr;
    }

    std::shared_ptr<const Physics::MeshShape> PhysicsMeshLibrary::Find(const AssetRef& mesh, bool is_convex,
                                                                       const Vector3& scale)
    {
        if (mesh.guid == Guid{})
        {
            return nullptr;
        }
        Model& model = this->GetModel(mesh.guid, nullptr);
        Request& request = GetRequest(model, mesh.file_id);
        if (FindGeometry(model.geometries.get(), mesh.file_id) == nullptr)
        {
            // 読めていないモデルは、モデルの警告が出ている。
            if (model.is_loaded && !request.is_missing_warned)
            {
                LogWarning("Physics", std::format("Mesh Collider のメッシュがファイルに無い（形が無い）: {}",
                                                  this->Describe(model, mesh.file_id)));
                request.is_missing_warned = true;
            }
            return nullptr;
        }
        if (Shape* const shape = FindShape(request, is_convex, scale))
        {
            shape->is_used = true;
            shape->is_unclaimed = false;
            return shape->shape;
        }
        if (std::ranges::any_of(request.failed_scales[is_convex ? 1 : 0],
                                [&](const Vector3& failed) { return IsSameScale(failed, scale); }))
        {
            return nullptr;
        }
        PreparedShape created{.request = {.mesh = mesh, .is_convex = is_convex, .scale = scale},
                              .geometries = model.geometries,
                              .shape = nullptr};
        CreateShape(created);
        this->StoreShape(model, request, created.request, created.shape);
        return created.shape;
    }

    void PhysicsMeshLibrary::StoreShape(const Model& model, Request& request, const Scene::MeshShapeRequest& shape,
                                        std::shared_ptr<const Physics::MeshShape> created)
    {
        const size_t kind = shape.is_convex ? 1 : 0;
        if (created != nullptr)
        {
            request.shapes[kind].push_back(Shape{.scale = shape.scale, .shape = std::move(created)});
            return;
        }
        std::vector<Vector3>& failed_scales = request.failed_scales[kind];
        if (failed_scales.size() >= MAX_FAILED_SCALE_COUNT)
        {
            failed_scales.erase(failed_scales.begin());
        }
        failed_scales.push_back(shape.scale);
        if (!request.is_shape_warned[kind])
        {
            LogWarning("Physics",
                       std::format("Mesh Collider の形を作れない（形が無い）: {}{}",
                                   this->Describe(model, request.file_id), shape.is_convex ? " Convex" : ""));
            request.is_shape_warned[kind] = true;
        }
    }

    void PhysicsMeshLibrary::CreateShape(PreparedShape& prepared)
    {
        const Geometry* const geometry = FindGeometry(prepared.geometries.get(), prepared.request.mesh.file_id);
        if (geometry == nullptr)
        {
            return;
        }
        auto created = Physics::MeshShape::Create(geometry->vertices, geometry->indices, prepared.request.scale,
                                                  prepared.request.is_convex);
        prepared.shape = created ? std::move(*created) : nullptr;
    }

    bool PhysicsMeshLibrary::IsSameShape(const Scene::MeshShapeRequest& a, const Scene::MeshShapeRequest& b)
    {
        return a.mesh == b.mesh && a.is_convex == b.is_convex && IsSameScale(a.scale, b.scale);
    }

    std::shared_ptr<const PhysicsMeshLibrary::Geometries> PhysicsMeshLibrary::FindGeometries(const AssetRef& mesh)
    {
        if (const auto found = this->models.find(mesh.guid); found != this->models.end())
        {
            return found->second.geometries;
        }
        const Asset::AssetGuid guid(mesh.guid);
        if (guid != Asset::BuiltinAssets::GetGuid())
        {
            const auto path = this->registry.FindPath(guid);
            if (!path || this->render_models == nullptr ||
                this->render_models->FindLoadedByPath(std::string(*path)) == nullptr)
            {
                return nullptr;
            }
            Model probe;
            this->SetPath(probe, *path);
            if (IsFileChanged(probe, this->stale_keys))
            {
                return nullptr;
            }
        }
        return this->GetModel(mesh.guid, nullptr).geometries;
    }

    std::shared_ptr<const Physics::MeshShape> PhysicsMeshLibrary::FindCreated(const Scene::MeshShapeRequest& shape)
    {
        const auto model = this->models.find(shape.mesh.guid);
        if (model == this->models.end())
        {
            return nullptr;
        }
        const auto request = std::ranges::find(model->second.requests, shape.mesh.file_id, &Request::file_id);
        if (request == model->second.requests.end())
        {
            return nullptr;
        }
        const Shape* const found = FindShape(*request, shape.is_convex, shape.scale);
        return found != nullptr ? found->shape : nullptr;
    }

    void PhysicsMeshLibrary::AddPrepared(PreparedShape&& prepared)
    {
        Model& model = this->GetModel(prepared.request.mesh.guid, prepared.geometries);
        if (model.geometries != prepared.geometries ||
            FindGeometry(model.geometries.get(), prepared.request.mesh.file_id) == nullptr)
        {
            return;
        }
        Request& request = GetRequest(model, prepared.request.mesh.file_id);
        Shape* shape = FindShape(request, prepared.request.is_convex, prepared.request.scale);
        if (shape == nullptr)
        {
            this->StoreShape(model, request, prepared.request, std::move(prepared.shape));
            shape = FindShape(request, prepared.request.is_convex, prepared.request.scale);
        }
        if (shape != nullptr)
        {
            shape->is_unclaimed = true;
        }
    }

    void PhysicsMeshLibrary::ReleaseUnclaimed()
    {
        for (auto& [guid, model] : this->models)
        {
            for (Request& request : model.requests)
            {
                for (std::vector<Shape>& shapes : request.shapes)
                {
                    for (Shape& shape : shapes)
                    {
                        shape.is_unclaimed = false;
                    }
                }
            }
        }
    }

    size_t PhysicsMeshLibrary::GetShapeCount() const noexcept
    {
        size_t count = 0;
        for (const auto& [guid, model] : this->models)
        {
            for (const Request& request : model.requests)
            {
                count += request.shapes[0].size() + request.shapes[1].size();
            }
        }
        return count;
    }

    uint32_t PhysicsMeshLibrary::GetFileReadCount() const noexcept
    {
        return this->file_read_count;
    }

    bool PhysicsMeshLibrary::IsFileChanged(const Model& model, const std::vector<std::string>& keys)
    {
        if (model.path_key.empty())
        {
            return false;
        }
        for (const std::string& key : keys)
        {
            // .meta は subAssets の並びを持つので、変わったら fileID の対応が変わる。
            if (key == model.path_key ||
                (key.size() == model.path_key.size() + 5 && key.starts_with(model.path_key) && EndsWith(key, ".meta")))
            {
                return true;
            }
            // .gltf が指す .bin の名前は読んでいない。同じフォルダの .bin は、全部を自分のものとみなす。
            if (!model.bin_directory_key.empty() && EndsWith(key, ".bin") &&
                key.find_last_of('/') + 1 == model.bin_directory_key.size() && key.starts_with(model.bin_directory_key))
            {
                return true;
            }
        }
        return false;
    }

    void PhysicsMeshLibrary::SetPath(Model& model, std::string_view path) const
    {
        model.registry_path = path;
        const std::filesystem::path full =
            this->project_root / std::filesystem::path(std::u8string(path.begin(), path.end()));
        const std::u8string text = std::filesystem::absolute(full).generic_u8string();
        model.path_key = NormalizePathKey(std::string(text.begin(), text.end()));
        model.bin_directory_key.clear();
        if (EndsWith(model.path_key, ".gltf"))
        {
            model.bin_directory_key = model.path_key.substr(0, model.path_key.find_last_of('/') + 1);
        }
    }

    bool PhysicsMeshLibrary::Refresh(Model& model, bool force_load, std::shared_ptr<const Geometries> prepared)
    {
        const auto path = this->registry.FindPath(model.guid);
        if (!path)
        {
            if (model.registry_path.empty())
            {
                return false;
            }
            // .meta ごと消えた。引けない参照と同じにする。
            LogWarning("Physics", std::format("Mesh Collider のメッシュが GUID の表から消えた（形が無い）: {}",
                                              model.registry_path));
            model.is_warned = true;
            model.is_loaded = false;
            model.registry_path.clear();
            model.path_key.clear();
            model.bin_directory_key.clear();
            model.geometries = nullptr;
            model.requests.clear();
            return true;
        }
        if (*path != model.registry_path)
        {
            this->SetPath(model, *path);
            return this->Load(model, std::move(prepared));
        }
        return force_load && this->Load(model, nullptr);
    }

    bool PhysicsMeshLibrary::Load(Model& model, std::shared_ptr<const Geometries> prepared)
    {
        const bool can_use_models = !model.has_read && !IsFileChanged(model, this->stale_keys);
        model.has_read = true;
        if (can_use_models && prepared == nullptr && this->render_models != nullptr)
        {
            if (const LoadedModel* const known = this->render_models->FindLoadedByPath(model.registry_path))
            {
                prepared = MakeGeometries(known->data, known->mesh_file_ids);
            }
        }
        if (can_use_models && prepared != nullptr)
        {
            model.is_warned = false;
            model.is_loaded = true;
            model.geometries = std::move(prepared);
            model.requests.clear();
            return true;
        }
        ++this->file_read_count;
        const auto loaded = LoadModelFile(this->project_root, model.registry_path);
        if (!loaded)
        {
            // 前の形を使い続ける。保存の途中の壊れた中身で、床が消えないようにするため。
            if (!model.is_warned)
            {
                LogWarning("Physics", std::format("Mesh Collider のメッシュを読めない（{}）: {}",
                                                  model.is_loaded ? "前の形で動く" : "形が無い", loaded.error()));
                model.is_warned = true;
            }
            return false;
        }
        model.is_warned = false;
        model.is_loaded = true;
        std::vector<int64_t> file_ids;
        for (const Asset::MetaSubAsset& sub_asset : loaded->meta.sub_assets)
        {
            if (sub_asset.type == "Mesh")
            {
                file_ids.push_back(sub_asset.file_id);
            }
        }
        model.geometries = MakeGeometries(loaded->model, file_ids);
        // 形も、作れなかった結果も、警告の印も、前の中身のもの。体は、次の刻みで新しい形を引く。
        model.requests.clear();
        return true;
    }

    std::shared_ptr<const PhysicsMeshLibrary::Geometries> PhysicsMeshLibrary::MakeGeometries(
        const Asset::ModelData& data, const std::vector<int64_t>& file_ids)
    {
        auto geometries = std::make_shared<Geometries>();
        const size_t count = std::min(data.meshes.size(), file_ids.size());
        for (size_t index = 0; index < count; ++index)
        {
            Geometry& geometry = geometries->emplace_back();
            geometry.file_id = file_ids[index];
            for (const Asset::MeshPrimitive& primitive : data.meshes[index].primitives)
            {
                const uint32_t base = static_cast<uint32_t>(geometry.vertices.size());
                for (const Asset::Vertex& vertex : primitive.vertices)
                {
                    geometry.vertices.push_back(vertex.position);
                }
                for (const uint32_t vertex_index : primitive.indices)
                {
                    geometry.indices.push_back(base + vertex_index);
                }
            }
        }
        return geometries;
    }

    std::string PhysicsMeshLibrary::Describe(const Model& model, int64_t file_id) const
    {
        return std::format("{} fileID {}", model.is_builtin ? std::string("内蔵のメッシュ") : model.registry_path,
                           file_id);
    }
}

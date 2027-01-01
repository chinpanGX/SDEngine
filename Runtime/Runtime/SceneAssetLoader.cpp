#include "Runtime/SceneAssetLoader.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <format>
#include <iterator>
#include <mutex>

#include <objbase.h>

#include "Asset/BuiltinAssets.h"
#include "Asset/MaterialLoader.h"
#include "Asset/ParticleMaterialLoader.h"
#include "Asset/TextureImporter.h"
#include "Core/Async.h"
#include "Core/Log.h"
#include "Core/TaskVoid.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"
#include "RenderPipeline/PostProcess/ProfileTextures.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/UiContentLibrary.h"
#include "Runtime/VolumeProfileFiles.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Render";
        // そろうまでの進みの上限。見つけた分だけで 1 になり、早く作るのを防ぐ。
        constexpr float INCOMPLETE_PROGRESS_LIMIT = 0.99f;

        using ParticleDesc = decltype(Asset::LoadParticleMaterialFile({}))::value_type;

        [[nodiscard]] std::filesystem::path FromUtf8(std::string_view text)
        {
            return std::filesystem::path(std::u8string(text.begin(), text.end()));
        }

        [[nodiscard]] std::string ToUtf8(const std::filesystem::path& path)
        {
            const std::u8string utf8 = path.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }

        [[nodiscard]] std::string ToLowerExtension(std::string_view path)
        {
            std::string extension = FromUtf8(path).extension().string();
            for (char& character : extension)
            {
                character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            }
            return extension;
        }

        [[nodiscard]] bool IsModelExtension(std::string_view extension)
        {
            return extension == ".gltf" || extension == ".glb" || extension == ".vrm" || extension == ".fbx";
        }

        // 画像として読む拡張子。テクスチャの読み直しが見張る拡張子と同じ。
        [[nodiscard]] bool IsImageExtension(std::string_view extension)
        {
            return extension == ".png" || extension == ".dds";
        }
    }

    // 読む画像 1 枚。resource_path が空でなければ、同梱のファイル（reference は使わない）。
    struct SceneAssetLoader::TextureRequest
    {
        AssetRef reference;
        bool is_srgb = false;
        std::filesystem::path resource_path;

        // MaterialCache の控えと同じ分け方。内蔵の画像だけ fileID でも分ける。
        [[nodiscard]] std::string MakeKey() const
        {
            if (!this->resource_path.empty())
            {
                return "resource:" + this->resource_path.generic_string();
            }
            const bool is_builtin = Asset::AssetGuid(this->reference.guid) == Asset::BuiltinAssets::GetGuid();
            return std::format("{}:{}:{}", this->reference.guid.ToString(), is_builtin ? this->reference.file_id : 0,
                               this->is_srgb);
        }
    };

    struct SceneAssetLoader::ReadModel
    {
        std::string path;
        Result<LoadedModel, std::string> loaded;
        // loaded が成功のときだけ使う。
        Result<RenderPipeline::DecodedModelTextures, RenderPipeline::TextureDecodeError> decoded;
    };

    struct SceneAssetLoader::ReadTexture
    {
        TextureRequest request;
        // 失敗の値は、表が警告に出す文。
        Result<Asset::TextureImage, std::string> image;
        // 警告に出す名前。
        std::string name;
    };

    struct SceneAssetLoader::ReadDocument
    {
        Asset::AssetGuid guid;
        Result<Asset::LitMaterialDesc, std::string> lit;
        Result<ParticleDesc, std::string> particle;
    };

    struct SceneAssetLoader::ReadProfile
    {
        std::string path;
        std::optional<RenderPipeline::VolumeProfile> profile;
    };

    struct SceneAssetLoader::ShapeWork
    {
        // 形の元を、このパスのモデルから取る。空なら、shape.geometries が始めから入っている。
        std::string model_path;
        PhysicsMeshLibrary::PreparedShape shape;
    };

    struct SceneAssetLoader::SentModel
    {
        std::string path;
        Result<LoadedModel, std::string> loaded;
        Result<RenderPipeline::GpuModel, RenderPipeline::TextureDecodeError> gpu;
    };

    struct SceneAssetLoader::SentTexture
    {
        TextureRequest request;
        Result<RenderPipeline::UploadedTexture, std::string> texture;
        // 画像の大きさ。読めなければ空。材質の表が無い Commit で、UI に渡す。
        std::optional<Vector2> size;
    };

    // ワーカーと受け渡す状態。ワーカーは、これだけに触る。
    struct SceneAssetLoader::Worker
    {
        // 読む物。始めたあとは、メインスレッドは触らない。registry は、始めたときの表の写し
        // （今の表は、メインスレッドが走査し直すため）。
        std::shared_ptr<const Asset::AssetRegistry> registry;
        std::filesystem::path project_root;
        std::vector<std::string> model_paths;
        std::vector<Asset::AssetGuid> material_guids;
        std::vector<std::string> profile_paths;
        std::vector<TextureRequest> textures;
        std::set<std::string> texture_keys;
        std::vector<ShapeWork> shapes;

        // 読んだ物。mutex で守る。
        std::mutex mutex;
        // モデルは大きいので、並びを伸ばすときに写さないよう list にする。
        std::list<ReadModel> read_models;
        std::vector<ReadTexture> read_textures;
        std::vector<ReadDocument> read_documents;
        std::vector<ReadProfile> read_profiles;
        std::vector<PhysicsMeshLibrary::PreparedShape> created_shapes;
        // 材質と Profile の中から見つけた画像の数と、読み終えた物の数。
        std::atomic<uint32_t> discovered_count{0};
        std::atomic<uint32_t> decoded_count{0};
        std::atomic<bool> is_done{false};

        [[nodiscard]] std::filesystem::path FullPath(std::string_view path) const
        {
            return this->project_root / FromUtf8(path);
        }

        void Discover(TextureRequest request)
        {
            if (this->texture_keys.insert(request.MakeKey()).second)
            {
                this->textures.push_back(std::move(request));
                this->discovered_count.fetch_add(1, std::memory_order_relaxed);
            }
        }

        void DiscoverAll(const std::vector<RenderPipeline::MaterialTextureUse>& uses)
        {
            for (const RenderPipeline::MaterialTextureUse& use : uses)
            {
                this->Discover({.reference = use.reference, .is_srgb = use.is_srgb});
            }
        }

        void ReadModelAt(const std::string& path)
        {
            ReadModel read{.path = path,
                           .loaded = ReadModelFile(*this->registry, this->project_root, path),
                           .decoded = std::unexpected(RenderPipeline::TextureDecodeError{})};
            if (read.loaded)
            {
                read.decoded = RenderPipeline::DecodeModelTextures(read.loaded->data, read.loaded->mtoon_materials);
                this->TakeGeometries(path, *read.loaded);
            }
            const std::scoped_lock lock(this->mutex);
            this->read_models.push_back(std::move(read));
        }

        // モデルはこのあとメインスレッドに渡すので、形の元を写しておく。
        void TakeGeometries(const std::string& path, const LoadedModel& model)
        {
            std::shared_ptr<const PhysicsMeshLibrary::Geometries> geometries;
            for (ShapeWork& work : this->shapes)
            {
                if (work.model_path == path)
                {
                    if (geometries == nullptr)
                    {
                        geometries = PhysicsMeshLibrary::MakeGeometries(model.data, model.mesh_file_ids);
                    }
                    work.shape.geometries = geometries;
                }
            }
        }

        void CreateShape(ShapeWork& work)
        {
            PhysicsMeshLibrary::CreateShape(work.shape);
            const std::scoped_lock lock(this->mutex);
            this->created_shapes.push_back(std::move(work.shape));
        }

        void ReadMaterial(const Asset::AssetGuid& guid)
        {
            // メッシュ用か粒用かは、使う側が決める。両方の読み方で読み、使われた方だけが警告になる。
            ReadDocument read{.guid = guid,
                              .lit = std::unexpected(
                                  std::format("GUID {} のマテリアルが GUID の表に無い（描かない）", guid.ToString())),
                              .particle = std::unexpected(std::format(
                                  "GUID {} の粒用のマテリアルが GUID の表に無い（粒を描かない）", guid.ToString()))};
            if (const auto path = this->registry->FindPath(guid))
            {
                const std::filesystem::path file = this->FullPath(*path);
                if (auto lit = Asset::LoadMaterialFile(file))
                {
                    this->DiscoverAll(RenderPipeline::ListTextures(*lit));
                    read.lit = std::move(*lit);
                }
                else
                {
                    read.lit =
                        std::unexpected(std::format("{} を読めない: {}（描かない）", *path, lit.error().message));
                }
                if (auto particle = Asset::LoadParticleMaterialFile(file))
                {
                    this->DiscoverAll(RenderPipeline::ListTextures(*particle));
                    read.particle = std::move(*particle);
                }
                else
                {
                    read.particle = std::unexpected(std::format(
                        "{} を粒用のマテリアルとして読めない: {}（粒を描かない）", *path, particle.error().message));
                }
            }
            const std::scoped_lock lock(this->mutex);
            this->read_documents.push_back(std::move(read));
        }

        void ReadProfileAt(const std::string& path)
        {
            ReadProfile read{.path = path, .profile = std::nullopt};
            if (auto loaded = RenderPipeline::LoadVolumeProfile(this->FullPath(path), this->registry.get()))
            {
                this->DiscoverAll(RenderPipeline::ListTextures(*loaded));
                if (auto grain = RenderPipeline::GetFilmGrainTexturePath(*loaded); !grain.empty())
                {
                    this->Discover({.resource_path = std::move(grain)});
                }
                read.profile = std::move(*loaded);
            }
            const std::scoped_lock lock(this->mutex);
            this->read_profiles.push_back(std::move(read));
        }

        void ReadTextureAt(const TextureRequest& request)
        {
            ReadTexture read{.request = request, .image = std::unexpected(std::string()), .name = {}};
            const Asset::ColorSpace color_space = request.is_srgb ? Asset::ColorSpace::Srgb : Asset::ColorSpace::Linear;
            // 失敗の文は、MaterialCache が自分で読んだときの警告と同じ。
            std::string_view fallback = "白で描く";
            std::string file;
            if (!request.resource_path.empty())
            {
                fallback = "掛けない";
                file = request.resource_path.generic_string();
                read.name = file;
            }
            else if (const Asset::AssetGuid guid(request.reference.guid); guid == Asset::BuiltinAssets::GetGuid())
            {
                if (const auto builtin = Asset::BuiltinAssets::GetTexturePath(guid, request.reference.file_id))
                {
                    file = ToUtf8(*builtin);
                    read.name = file;
                }
                else
                {
                    read.image = std::unexpected(
                        std::format("fileID {} は内蔵の画像ではない（白で描く）", request.reference.file_id));
                }
            }
            else if (const auto path = this->registry->FindPath(guid))
            {
                file = ToUtf8(this->FullPath(*path));
                read.name = std::string(*path);
            }
            else
            {
                read.image =
                    std::unexpected(std::format("GUID {} のテクスチャが GUID の表に無い（白で描く）", guid.ToString()));
            }
            if (!file.empty())
            {
                if (auto image = Asset::ImportTexture(file, color_space))
                {
                    read.image = std::move(*image);
                }
                else
                {
                    read.image = std::unexpected(std::format("{} を読めない: 0x{:08X}（{}）", read.name,
                                                             static_cast<uint32_t>(image.error()), fallback));
                }
            }
            const std::scoped_lock lock(this->mutex);
            this->read_textures.push_back(std::move(read));
        }

        // ワーカースレッドで呼ぶ。この関数の中では co_await しない（COM の初期化と終わりを、同じスレッドで行うため）。
        void ReadAll()
        {
            // 画像の読み込みが WIC を使う。
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const auto finish_one = [this] { this->decoded_count.fetch_add(1, std::memory_order_relaxed); };
            for (const std::string& path : this->model_paths)
            {
                this->ReadModelAt(path);
                finish_one();
            }
            for (const Asset::AssetGuid& guid : this->material_guids)
            {
                this->ReadMaterial(guid);
                finish_one();
            }
            for (const std::string& path : this->profile_paths)
            {
                this->ReadProfileAt(path);
                finish_one();
            }
            // 材質と Profile が見つけた画像で、並びが伸びている。
            for (size_t index = 0; index < this->textures.size(); ++index)
            {
                this->ReadTextureAt(this->textures[index]);
                finish_one();
            }
            // 最後に作る。作っているあいだに、メインスレッドが画像の転送を進められる。
            for (ShapeWork& work : this->shapes)
            {
                this->CreateShape(work);
                finish_one();
            }
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
        }
    };

    namespace
    {
        template <typename WorkerType> TaskVoid RunWorker(std::shared_ptr<WorkerType> worker)
        {
            co_await Async::SwitchToThreadPool();
            try
            {
                worker->ReadAll();
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (const std::exception& error)
            {
                // 読んだ分だけを渡す。終わりの印を立てないと、進みが止まったままになる。
                LogError(LOG_CATEGORY, std::format("シーンのアセットを読む途中で例外: {}", error.what()));
            }
            worker->is_done.store(true, std::memory_order_release);
        }
    }

    SceneAssetLoader::SceneAssetLoader(const Asset::AssetRegistry& registry_, std::filesystem::path project_root_,
                                       ModelLibrary& models_, RenderPipeline::TextureUploader& textures_,
                                       RenderPipeline::ModelUploader& uploader_)
        : registry(registry_), project_root(std::move(project_root_)), models(models_), textures(textures_),
          uploader(uploader_)
    {
    }

    SceneAssetLoader::~SceneAssetLoader()
    {
        this->Cancel();
    }

    void SceneAssetLoader::SetMaterials(RenderPipeline::MaterialCache* materials_,
                                        RenderPipeline::ParticleMaterialCache* particle_materials_) noexcept
    {
        this->materials = materials_;
        this->particle_materials = particle_materials_;
    }

    void SceneAssetLoader::SetUiContent(UiContentLibrary* ui_content_) noexcept
    {
        this->ui_content = ui_content_;
    }

    void SceneAssetLoader::SetVolumeProfiles(VolumeProfileFiles* files, VolumeProfileResolver find_sent_)
    {
        this->profile_files = files;
        this->find_sent = std::move(find_sent_);
    }

    void SceneAssetLoader::SetPhysicsMeshes(PhysicsMeshLibrary* physics_meshes_) noexcept
    {
        this->physics_meshes = physics_meshes_;
    }

    bool SceneAssetLoader::IsActive() const noexcept
    {
        return this->is_active;
    }

    float SceneAssetLoader::GetProgress() const
    {
        return this->is_active ? this->best_progress : 1.0f;
    }

    bool SceneAssetLoader::RequestTexture(TextureRequest request, std::vector<TextureRequest>& requests)
    {
        if (request.resource_path.empty() && this->materials != nullptr &&
            this->materials->HasTexture(request.reference, request.is_srgb))
        {
            return false;
        }
        if (!this->held_textures.insert(request.MakeKey()).second)
        {
            return false;
        }
        requests.push_back(std::move(request));
        return true;
    }

    void SceneAssetLoader::AddProfileTextures(const RenderPipeline::VolumeProfile& profile,
                                              std::vector<TextureRequest>& requests)
    {
        for (const RenderPipeline::MaterialTextureUse& use : RenderPipeline::ListTextures(profile))
        {
            (void)this->RequestTexture({.reference = use.reference, .is_srgb = use.is_srgb}, requests);
        }
        if (auto grain = RenderPipeline::GetFilmGrainTexturePath(profile); !grain.empty())
        {
            (void)this->RequestTexture({.resource_path = std::move(grain)}, requests);
        }
    }

    void SceneAssetLoader::RequestShapes(std::span<const Scene::MeshShapeRequest> requests, Worker& next)
    {
        if (this->physics_meshes == nullptr)
        {
            return;
        }
        // 前に渡して、まだ引かれていない形は、もう待たない。
        this->physics_meshes->ReleaseUnclaimed();
        std::vector<Scene::MeshShapeRequest> seen;
        for (const Scene::MeshShapeRequest& request : requests)
        {
            if (std::ranges::any_of(seen, [&request](const Scene::MeshShapeRequest& other) {
                    return PhysicsMeshLibrary::IsSameShape(other, request);
                }))
            {
                continue;
            }
            seen.push_back(request);
            ShapeWork work{.model_path = {},
                           .shape = {.request = request,
                                     .geometries = this->physics_meshes->FindGeometries(request.mesh),
                                     .shape = this->physics_meshes->FindCreated(request)}};
            if (work.shape.shape != nullptr)
            {
                this->shapes.push_back(std::move(work.shape));
                continue;
            }
            if (work.shape.geometries == nullptr)
            {
                const auto path = this->registry.FindPath(Asset::AssetGuid(request.mesh.guid));
                if (!path || !std::ranges::contains(next.model_paths, *path))
                {
                    continue;
                }
                work.model_path = *path;
            }
            next.shapes.push_back(std::move(work));
        }
    }

    void SceneAssetLoader::SendShapes()
    {
        if (this->physics_meshes != nullptr)
        {
            for (PhysicsMeshLibrary::PreparedShape& shape : this->shapes)
            {
                // モデルを読めなかった形は渡さない。引かれたときに、表が警告を出す。
                if (shape.geometries != nullptr)
                {
                    this->physics_meshes->AddPrepared(std::move(shape));
                }
            }
        }
        this->shapes.clear();
    }

    void SceneAssetLoader::Begin(std::span<const AssetRef> references,
                                 std::span<const Scene::MeshShapeRequest> shape_requests)
    {
        this->Cancel();
        auto next = std::make_shared<Worker>();
        std::set<std::string> seen_paths;
        // 編集のある .mat。ファイルは読まないが、読む物の 1 つに数える（編集が指す画像を、作る前に読むため）。
        uint32_t edited_count = 0;
        for (const AssetRef& reference : references)
        {
            const Asset::AssetGuid guid(reference.guid);
            if (guid == Asset::BuiltinAssets::GetGuid())
            {
                // 内蔵のメッシュと材質には、ファイルが無い。画像だけを読む。
                if (Asset::BuiltinAssets::GetTexturePath(guid, reference.file_id))
                {
                    this->sprite_references.push_back(reference);
                    (void)this->RequestTexture({.reference = reference, .is_srgb = true}, next->textures);
                }
                continue;
            }
            const auto found = this->registry.FindPath(guid);
            if (!found || !seen_paths.insert(std::string(*found)).second)
            {
                continue;
            }
            const std::string path(*found);
            const std::string extension = ToLowerExtension(path);
            if (IsModelExtension(extension))
            {
                if (!this->models.IsKnown(path))
                {
                    next->model_paths.push_back(path);
                }
            }
            else if (extension == ".mat")
            {
                this->material_guids.push_back(guid);
                const bool has_tables = this->materials != nullptr && this->particle_materials != nullptr;
                if (has_tables && (this->materials->FindEditedDesc(guid) != nullptr ||
                                   this->particle_materials->FindEditedDesc(guid) != nullptr))
                {
                    ++edited_count;
                }
                else if (!has_tables ||
                         !(this->materials->HasDocument(guid) || this->particle_materials->HasDocument(guid)))
                {
                    next->material_guids.push_back(guid);
                }
            }
            else if (extension == ".volumeprofile")
            {
                const RenderPipeline::VolumeProfile* known =
                    this->find_sent ? this->find_sent(guid.ToString()) : nullptr;
                if (known == nullptr && this->profile_files != nullptr)
                {
                    known = this->profile_files->FindLoaded(path);
                }
                if (known != nullptr)
                {
                    this->AddProfileTextures(*known, next->textures);
                }
                else
                {
                    next->profile_paths.push_back(path);
                }
            }
            else if (IsImageExtension(extension))
            {
                this->sprite_references.push_back(reference);
                (void)this->RequestTexture({.reference = reference, .is_srgb = true}, next->textures);
            }
        }
        this->RequestShapes(shape_requests, *next);
        const uint32_t read_count =
            static_cast<uint32_t>(next->model_paths.size() + next->material_guids.size() + next->profile_paths.size() +
                                  next->textures.size() + next->shapes.size());
        this->found_count = read_count + edited_count;
        this->decoded_count = edited_count;
        this->uploaded_count = edited_count;
        if (this->found_count == 0)
        {
            this->material_guids.clear();
            return;
        }
        this->is_active = true;
        this->StartWorker(std::move(next));
    }

    void SceneAssetLoader::StartWorker(std::shared_ptr<Worker> next)
    {
        next->registry = std::make_shared<const Asset::AssetRegistry>(this->registry);
        next->project_root = this->project_root;
        for (const TextureRequest& request : next->textures)
        {
            next->texture_keys.insert(request.MakeKey());
        }
        this->worker = std::move(next);
        RunWorker(this->worker).Forget();
    }

    void SceneAssetLoader::ReceiveFromWorker()
    {
        if (this->worker == nullptr)
        {
            return;
        }
        std::vector<ReadTexture> read_textures;
        std::vector<ReadDocument> read_documents;
        std::vector<ReadProfile> read_profiles;
        std::vector<PhysicsMeshLibrary::PreparedShape> created_shapes;
        {
            // モデルの並びも、ワーカーが足している途中かもしれない。鍵を取ってから移す。
            const std::scoped_lock lock(this->worker->mutex);
            this->waiting_models.splice(this->waiting_models.end(), this->worker->read_models);
            read_textures.swap(this->worker->read_textures);
            read_documents.swap(this->worker->read_documents);
            read_profiles.swap(this->worker->read_profiles);
            created_shapes.swap(this->worker->created_shapes);
        }
        for (ReadTexture& read : read_textures)
        {
            this->held_textures.insert(read.request.MakeKey());
            this->waiting_textures.push_back(std::move(read));
        }
        // 材質と Profile と形には、転送が無い。読み終えたときに、転送も済みに数える。
        this->uploaded_count +=
            static_cast<uint32_t>(read_documents.size() + read_profiles.size() + created_shapes.size());
        std::ranges::move(read_documents, std::back_inserter(this->documents));
        std::ranges::move(read_profiles, std::back_inserter(this->profiles));
        std::ranges::move(created_shapes, std::back_inserter(this->shapes));
    }

    void SceneAssetLoader::UploadModels(RenderPipeline::UploadBudget& budget)
    {
        while (!this->waiting_models.empty())
        {
            ReadModel& front = this->waiting_models.front();
            SentModel sent{.path = front.path,
                           .loaded = std::unexpected(std::string()),
                           .gpu = std::unexpected(RenderPipeline::TextureDecodeError{})};
            if (front.loaded && !front.decoded)
            {
                // 復号のエラーは、どの画像が壊れているかの文と一緒に、そのまま渡す。
                sent.gpu = std::unexpected(std::move(front.decoded.error()));
            }
            else if (front.loaded)
            {
                if (this->job == nullptr)
                {
                    this->job = std::make_unique<RenderPipeline::ModelUploadJob>(
                        this->uploader, front.loaded->data, front.loaded->mtoon_materials, std::move(*front.decoded));
                }
                const auto finished = this->job->Advance(budget);
                if (finished && !*finished)
                {
                    return;
                }
                if (finished)
                {
                    sent.gpu = this->job->Take();
                }
                else
                {
                    sent.gpu = std::unexpected(RenderPipeline::TextureDecodeError{.code = finished.error()});
                }
                this->job.reset();
            }
            sent.loaded = std::move(front.loaded);
            this->sent_models.push_back(std::move(sent));
            this->waiting_models.pop_front();
            ++this->uploaded_count;
        }
    }

    void SceneAssetLoader::UploadTextures(RenderPipeline::UploadBudget& budget)
    {
        while (!this->waiting_textures.empty())
        {
            ReadTexture& front = this->waiting_textures.front();
            const TextureRequest& request = front.request;
            // ワーカーが材質の中から見つけた画像は、読む前に表を調べられない。送る前に調べ、あれば捨てる。
            const bool is_known = request.resource_path.empty() && this->materials != nullptr &&
                                  this->materials->HasTexture(request.reference, request.is_srgb);
            if (!is_known)
            {
                SentTexture sent{.request = request, .texture = std::unexpected(std::string()), .size = std::nullopt};
                if (!front.image)
                {
                    sent.texture = std::unexpected(std::move(front.image.error()));
                }
                else
                {
                    const Asset::TextureImage& image = *front.image;
                    if (!budget.TryTake(this->textures.GetStagingBytes(image)))
                    {
                        return;
                    }
                    sent.size = Vector2{static_cast<float>(image.width), static_cast<float>(image.height)};
                    auto uploaded = this->textures.Upload(image, RenderPipeline::UploadMethod::Temporary);
                    if (uploaded)
                    {
                        sent.texture =
                            RenderPipeline::UploadedTexture{.texture = std::move(*uploaded),
                                                            .info = {request.is_srgb, image.width, image.height,
                                                                     static_cast<uint32_t>(image.mips.size())}};
                    }
                    else
                    {
                        sent.texture =
                            std::unexpected(std::format("{} を GPU に載せられない: 0x{:08X}（{}）", front.name,
                                                        static_cast<uint32_t>(uploaded.error()),
                                                        request.resource_path.empty() ? "白で描く" : "掛けない"));
                    }
                }
                this->sent_textures.push_back(std::move(sent));
            }
            this->waiting_textures.pop_front();
            ++this->uploaded_count;
        }
    }

    std::vector<SceneAssetLoader::TextureRequest> SceneAssetLoader::ListMissingEditTextures()
    {
        std::vector<TextureRequest> missing;
        const auto add = [this, &missing](const std::vector<RenderPipeline::MaterialTextureUse>& uses) {
            for (const RenderPipeline::MaterialTextureUse& use : uses)
            {
                (void)this->RequestTexture({.reference = use.reference, .is_srgb = use.is_srgb}, missing);
            }
        };
        for (const Asset::AssetGuid& guid : this->material_guids)
        {
            if (const auto* lit = this->materials->FindEditedDesc(guid))
            {
                add(RenderPipeline::ListTextures(*lit));
            }
            if (const auto* particle = this->particle_materials->FindEditedDesc(guid))
            {
                add(RenderPipeline::ListTextures(*particle));
            }
        }
        return missing;
    }

    RenderPipeline::UploadBudget SceneAssetLoader::Update(uint64_t limit_bytes)
    {
        RenderPipeline::UploadBudget budget(limit_bytes);
        if (!this->is_active || this->is_complete)
        {
            return budget;
        }
        // 終わりの印を先に読む。印のあとに受け取れば、ワーカーの結果を取りこぼさない。
        const bool is_worker_done = this->worker->is_done.load(std::memory_order_acquire);
        this->ReceiveFromWorker();
        this->UploadModels(budget);
        this->UploadTextures(budget);

        uint32_t found = this->found_count + this->worker->discovered_count.load(std::memory_order_relaxed);
        uint32_t decoded = this->decoded_count + this->worker->decoded_count.load(std::memory_order_relaxed);
        const bool has_tables = this->materials != nullptr && this->particle_materials != nullptr;
        if (is_worker_done && this->waiting_models.empty() && this->waiting_textures.empty() && has_tables)
        {
            // 編集は、読んでいる途中にも入る。送り終えるたびに、編集が指す画像を調べ直す。
            std::vector<TextureRequest> missing = this->ListMissingEditTextures();
            if (missing.empty())
            {
                this->is_complete = true;
            }
            else
            {
                // 前のワーカーの数を引き継いでから、足りない画像だけを読むワーカーに替える。
                this->found_count = found + static_cast<uint32_t>(missing.size());
                this->decoded_count = decoded;
                found = this->found_count;
                auto next = std::make_shared<Worker>();
                next->textures = std::move(missing);
                this->StartWorker(std::move(next));
            }
        }
        const float value = static_cast<float>(decoded + this->uploaded_count) / (static_cast<float>(found) * 2.0f);
        const float progress = this->is_complete ? 1.0f : std::min(value, INCOMPLETE_PROGRESS_LIMIT);
        this->best_progress = std::max(this->best_progress, progress);
        return budget;
    }

    void SceneAssetLoader::SendImageSizes()
    {
        if (this->ui_content == nullptr || this->materials == nullptr)
        {
            return;
        }
        for (const AssetRef& reference : this->sprite_references)
        {
            // 表に無い画像（読み終える前に Commit された）は渡さない。空を渡すと、読めない画像として残るため。
            if (this->materials->HasTexture(reference, true))
            {
                const auto info = this->materials->GetTextureInfo(reference, true);
                this->ui_content->SetImageSize(
                    reference, info.transform([](const RenderPipeline::LookupTextureInfo& found) {
                        return Vector2{static_cast<float>(found.width), static_cast<float>(found.height)};
                    }));
            }
        }
    }

    void SceneAssetLoader::Commit()
    {
        if (!this->is_active)
        {
            // 読む物が無くても、大きさは渡す（今のシーンが読んだ画像を、次のシーンの Image が使うとき）。
            this->SendImageSizes();
            this->sprite_references.clear();
            this->SendShapes();
            return;
        }
        // 途中の物は捨てる。送り終えた物だけを渡す。
        this->job.reset();
        uint32_t model_count = 0;
        uint32_t texture_count = 0;
        for (SentModel& sent : this->sent_models)
        {
            const bool is_uploaded = sent.loaded.has_value() && sent.gpu.has_value();
            if (this->models.AddLoaded(sent.path, std::move(sent.loaded), std::move(sent.gpu)))
            {
                model_count += is_uploaded ? 1 : 0;
            }
            else if (sent.gpu)
            {
                // 今のシーンが先に読んだ。重なった分を捨てる。
                this->uploader.Release(std::move(*sent.gpu));
            }
        }
        this->sent_models.clear();
        const bool has_tables = this->materials != nullptr && this->particle_materials != nullptr;
        for (SentTexture& sent : this->sent_textures)
        {
            const TextureRequest& request = sent.request;
            if (!has_tables)
            {
                // 表に渡せないので、送った画像の大きさをそのまま渡す。
                if (this->ui_content != nullptr && request.is_srgb && request.resource_path.empty() &&
                    std::ranges::contains(this->sprite_references, request.reference))
                {
                    this->ui_content->SetImageSize(request.reference, sent.size);
                }
                continue;
            }
            texture_count += sent.texture ? 1 : 0;
            if (request.resource_path.empty())
            {
                this->materials->AddTexture(request.reference, request.is_srgb, std::move(sent.texture));
            }
            else
            {
                this->materials->AddResourceTexture(request.resource_path, std::move(sent.texture));
            }
        }
        if (has_tables)
        {
            this->sent_textures.clear();
            for (ReadDocument& read : this->documents)
            {
                this->materials->AddDocument(read.guid, std::move(read.lit));
                this->particle_materials->AddDocument(read.guid, std::move(read.particle));
            }
            // 表に渡したあとに引く。裏で送らなかった画像（今のシーンが先に読んだ画像）の大きさも、表から分かる。
            this->SendImageSizes();
        }
        if (this->profile_files != nullptr)
        {
            for (ReadProfile& read : this->profiles)
            {
                this->profile_files->AddLoaded(read.path, std::move(read.profile));
            }
        }
        this->SendShapes();
        LogInfo(LOG_CATEGORY,
                std::format("シーンのアセットを裏で読んだ: モデル {}、画像 {}", model_count, texture_count));
        // 表が無くて渡せなかった画像は、ここで Release に渡る。最初に使うときに、表が自分で読む。
        this->DropAll();
    }

    void SceneAssetLoader::Cancel()
    {
        this->DropAll();
    }

    void SceneAssetLoader::DropAll()
    {
        // ワーカーは最後まで読み、結果は状態と一緒に消える。
        this->worker.reset();
        this->job.reset();
        this->waiting_models.clear();
        this->waiting_textures.clear();
        for (SentModel& sent : this->sent_models)
        {
            if (sent.gpu)
            {
                this->uploader.Release(std::move(*sent.gpu));
            }
        }
        this->sent_models.clear();
        for (SentTexture& sent : this->sent_textures)
        {
            if (sent.texture)
            {
                this->textures.Release(std::move(sent.texture->texture));
            }
        }
        this->sent_textures.clear();
        this->documents.clear();
        this->profiles.clear();
        this->shapes.clear();
        this->material_guids.clear();
        this->sprite_references.clear();
        this->held_textures.clear();
        this->found_count = 0;
        this->decoded_count = 0;
        this->uploaded_count = 0;
        this->best_progress = 0.0f;
        this->is_active = false;
        this->is_complete = false;
    }
}

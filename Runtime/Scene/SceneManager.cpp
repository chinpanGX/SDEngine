#include "pch.h"
#include "Scene/SceneManager.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <concepts>
#include <expected>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <new>
#include <ranges>
#include <utility>

#include <nlohmann/json.hpp>

#include "Asset/SceneGuidRemap.h"
#include "Core/Log.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/Result.h"
#include "Core/Async.h"
#include "Core/TaskVoid.h"
#include "Core/TerminateHandler.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/RenderSettings.h"
#include "Scene/Scene.h"
#include "Scene/SceneAssetPreloader.h"
#include "Scene/SceneAssetReferences.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneMembership.h"
#include "Scene/SceneWriter.h"
#include "Scene/TransformSystem.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Scene";
        // 文書を確かめ終えたときと、エンティティを作る前までの進み。
        constexpr float DOCUMENT_PROGRESS = 0.1f;
        constexpr float READY_PROGRESS = 0.9f;

        // std::filesystem::path を通さない。char の文字列を、Windows の既定のコードページで読んでしまうため。
        [[nodiscard]] std::string GetSceneName(std::string_view path)
        {
            const size_t slash = path.find_last_of("/\\");
            std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
            const size_t dot = name.find_last_of('.');
            return std::string(dot == std::string_view::npos ? name : name.substr(0, dot));
        }

        // シーンのパスは ASCII の大文字と小文字を区別しない（一覧から引くときと同じ）。
        [[nodiscard]] bool EqualsIgnoreCase(std::string_view left, std::string_view right)
        {
            return std::ranges::equal(left, right, [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
        }

        [[nodiscard]] SceneInfo MakeSceneInfo(std::string path, int32_t build_index)
        {
            SceneInfo info;
            info.name = GetSceneName(path);
            info.path = std::move(path);
            info.build_index = build_index;
            return info;
        }

        [[nodiscard]] bool IsPersistent(Entity entity)
        {
            return entity.Has<SceneMembership>() && entity.Read<SceneMembership>().load_index == PERSISTENT_LOAD_INDEX;
        }

        void MarkPersistentRoot(Entity entity)
        {
            if (entity.Has<Parent>())
            {
                LogWarning(LOG_CATEGORY, std::format("根でないエンティティは、シーンの切り替えで残せない: {}",
                                                     entity.Has<EntityInfo>() ? entity.Read<EntityInfo>().name
                                                                              : entity.GetGuid().ToString()));
                return;
            }
            Scene::MarkPersistent(entity);
        }

        [[nodiscard]] bool HasEntityRef(const FieldInfo& field)
        {
            switch (field.type)
            {
            case FieldType::Ref:
                return field.ref.has_value() && field.ref->kind == RefKind::Entity;
            case FieldType::List:
                return field.element != nullptr && HasEntityRef(*field.element);
            case FieldType::Struct: {
                const auto info = TypeRegistry::Get().FindStruct(field.struct_name);
                return info.has_value() && std::ranges::any_of(info->get().fields, HasEntityRef);
            }
            default:
                return false;
            }
        }

        // value（field の値の JSON）の中の、scene に無いエンティティへの参照を空にする。1 つでも変えたら true。
        // 並びの要素は、番号に意味があるので消さない。
        [[nodiscard]] bool ClearDeadRefs(Scene& scene, const FieldInfo& field, nlohmann::json& value)
        {
            if (!HasEntityRef(field) || value.is_null())
            {
                return false;
            }
            bool is_changed = false;
            if (field.type == FieldType::List)
            {
                for (nlohmann::json& element : value)
                {
                    is_changed |= ClearDeadRefs(scene, *field.element, element);
                }
            }
            else if (field.type == FieldType::Struct)
            {
                for (const FieldInfo& member : TypeRegistry::Get().FindStruct(field.struct_name)->get().fields)
                {
                    is_changed |= ClearDeadRefs(scene, member, value.at(member.name));
                }
            }
            else
            {
                const auto guid = Guid::Parse(value.at("entity").get_ref<const std::string&>());
                if (!guid.has_value() || !scene.FindEntity(*guid).has_value())
                {
                    value = nullptr;
                    is_changed = true;
                }
            }
            return is_changed;
        }

        // 読む元から文字列を引いて、解析する。どのスレッドからも呼べる。失敗の値は、ログに出す文。
        // start_text が空でなければ、読む元の代わりに使う。
        // ファイルを読む関数の境目。想定外の例外（ryml、nlohmann、標準ライブラリ、読む元の関数）は、ここで捕まえる。
        [[nodiscard]] Result<Asset::SceneFileData, std::string> ReadSceneDocument(const SceneReadSources& sources,
                                                                                  std::string_view path,
                                                                                  const std::string* start_text)
        {
            try
            {
                const std::optional<std::string> file_text =
                    start_text != nullptr || !sources.scenes ? std::optional<std::string>() : sources.scenes(path);
                if (start_text == nullptr && !file_text.has_value())
                {
                    return std::unexpected(std::format("シーンのファイルを読めない: {}", path));
                }
                auto file = Asset::ParseSceneYaml(start_text != nullptr ? *start_text : *file_text, sources.prefabs,
                                                  sources.scripts);
                if (!file)
                {
                    return std::unexpected(std::format("シーンを読めない: {}（{} 行目）: {}", path, file.error().line,
                                                       file.error().message));
                }
                return std::move(*file);
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                return std::unexpected(std::format("シーンを読む途中で例外が起きた: {}: {}", path,
                                                   DescribeException(std::current_exception())));
            }
        }

        // 文字列の読み込みと解析を、ワーカーで行う。メインスレッドは、is_done を見てから結果を受け取る。
        // load だけに触る。SceneManager には触らない。
        template <typename Load> TaskVoid RunDocumentLoad(std::shared_ptr<Load> load)
        {
            co_await Async::SwitchToThreadPool();
            auto file =
                ReadSceneDocument(load->sources, load->path, load->start_text.empty() ? nullptr : &load->start_text);
            if (file)
            {
                load->file = std::move(*file);
            }
            else
            {
                load->error = std::move(file.error());
            }
            load->is_done.store(true, std::memory_order_release);
        }

        // 一覧のオンの行から引く。引けなければ、ログに出して空を返す。
        template <typename Key>
        [[nodiscard]] std::optional<Asset::BuildSceneMatch> FindListedScene(bool is_playing,
                                                                            const Asset::BuildSceneList* build_scenes,
                                                                            const Key& key)
        {
            if (!is_playing)
            {
                LogWarning(LOG_CATEGORY, std::format("再生していないので、シーンを切り替えない: {}", key));
                return std::nullopt;
            }
            if (build_scenes == nullptr)
            {
                LogError(LOG_CATEGORY, std::format("書き出すシーンの一覧が無いので、シーンを切り替えない: {}", key));
                return std::nullopt;
            }
            Result<Asset::BuildSceneMatch, std::string> match;
            if constexpr (std::integral<Key>)
            {
                match = build_scenes->FindByIndex(key);
            }
            else
            {
                match = build_scenes->FindByName(key);
            }
            if (!match)
            {
                LogError(LOG_CATEGORY, match.error());
                return std::nullopt;
            }
            return std::move(*match);
        }

        // 残したエンティティの、消えたエンティティへの参照を空にする。
        void ClearDeadRefsOfPersistent(Scene& scene)
        {
            struct RefField
            {
                std::reference_wrapper<const ComponentOps> ops;
                std::reference_wrapper<const FieldInfo> field;
            };
            std::vector<RefField> ref_fields;
            for (const ComponentOps& ops : ComponentRegistry::Get().GetAll())
            {
                if (const auto type = TypeRegistry::Get().FindComponent(ops.GetTypeName()); type.has_value())
                {
                    for (const FieldInfo& field : type->get().fields)
                    {
                        if (HasEntityRef(field))
                        {
                            ref_fields.push_back({ops, field});
                        }
                    }
                }
            }

            scene.ForEach<SceneMembership>([&](Entity entity) {
                if (!IsPersistent(entity))
                {
                    return;
                }
                for (const RefField& target : ref_fields)
                {
                    const ComponentOps& ops = target.ops;
                    const FieldInfo& field = target.field;
                    if (!ops.Has(entity))
                    {
                        continue;
                    }
                    nlohmann::json value = field.read(ops.ReadPointer(entity));
                    // WritePointer は世代番号を進めるので、変わったときだけ呼ぶ。
                    if (ClearDeadRefs(scene, field, value) && !field.write(ops.WritePointer(entity), value))
                    {
                        LogError(LOG_CATEGORY, std::format("消えたエンティティへの参照を空にできない: {}.{}",
                                                           ops.GetTypeName(), field.name));
                    }
                }
            });
        }
    }

    struct SceneManager::DocumentLoad
    {
        std::string path;
        SceneReadSources sources;
        // 最初のシーンを読み直すときの中身。使わなければ空。
        std::string start_text;
        // 下の 2 つは、is_done が真になるまでワーカーだけが触る。
        std::optional<Asset::SceneFileData> file;
        std::string error;
        std::atomic<bool> is_done = false;
    };

    SceneTextSource MakeSceneTextSource(std::filesystem::path project_root)
    {
        return [root = std::move(project_root)](std::string_view path) -> std::optional<std::string> {
            const std::filesystem::path relative(std::u8string(path.begin(), path.end()));
            // 一覧のファイルは人が書けるので、プロジェクトの外を読ませない。
            if (relative.empty() || relative.is_absolute() || relative.has_root_name() ||
                std::ranges::find(relative, std::filesystem::path("..")) != relative.end())
            {
                return std::nullopt;
            }
            std::ifstream stream(root / relative, std::ios::binary);
            if (!stream)
            {
                return std::nullopt;
            }
            return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        };
    }

    void SceneManager::LoadScene(std::string_view name_or_path)
    {
        if (auto match = FindListedScene(this->is_playing, this->sources.build_scenes, name_or_path))
        {
            this->pending.push_back(Request{.path = std::move(match->path), .build_index = match->build_index});
        }
    }

    void SceneManager::LoadScene(int32_t build_index)
    {
        if (auto match = FindListedScene(this->is_playing, this->sources.build_scenes, build_index))
        {
            this->pending.push_back(Request{.path = std::move(match->path), .build_index = match->build_index});
        }
    }

    std::shared_ptr<SceneLoadOperation> SceneManager::LoadSceneAsync(std::string_view name_or_path)
    {
        auto match = FindListedScene(this->is_playing, this->sources.build_scenes, name_or_path);
        if (!match)
        {
            return nullptr;
        }
        auto operation = std::make_shared<SceneLoadOperation>();
        this->pending.push_back(
            Request{.path = std::move(match->path), .build_index = match->build_index, .operation = operation});
        return operation;
    }

    std::shared_ptr<SceneLoadOperation> SceneManager::LoadSceneAsync(int32_t build_index)
    {
        auto match = FindListedScene(this->is_playing, this->sources.build_scenes, build_index);
        if (!match)
        {
            return nullptr;
        }
        auto operation = std::make_shared<SceneLoadOperation>();
        this->pending.push_back(
            Request{.path = std::move(match->path), .build_index = match->build_index, .operation = operation});
        return operation;
    }

    void SceneManager::DontDestroyOnLoad(Entity entity)
    {
        if (!this->is_playing)
        {
            LogWarning(LOG_CATEGORY, "再生していないので、シーンの切り替えで残すエンティティにしない");
            return;
        }
        MarkPersistentRoot(entity);
    }

    void SceneManager::DontDestroyOnLoad(const Guid& entity)
    {
        if (!this->is_playing)
        {
            LogWarning(LOG_CATEGORY, "再生していないので、シーンの切り替えで残すエンティティにしない");
            return;
        }
        this->pending_persistent.push_back(entity);
    }

    const SceneInfo& SceneManager::GetActiveScene() const noexcept
    {
        return this->active_scene;
    }

    std::span<const SceneEvent> SceneManager::GetSceneEvents() const noexcept
    {
        return this->events;
    }

    void SceneManager::SetSources(SceneManagerSources new_sources)
    {
        this->sources = std::move(new_sources);
    }

    void SceneManager::SetAssetPreloader(ISceneAssetPreloader* new_preloader) noexcept
    {
        if (new_preloader == this->preloader)
        {
            return;
        }
        // 前の入口は、これから壊れる。途中の読み込みは、入口が自分で捨てる。
        for (Request& request : this->pending)
        {
            request.is_preloading = false;
        }
        this->preloader = new_preloader;
    }

    void SceneManager::SetStartScene(std::string path, StartSceneContents contents)
    {
        this->start_contents = contents;
        int32_t build_index = -1;
        if (this->sources.build_scenes != nullptr && !path.empty())
        {
            if (const auto match = this->sources.build_scenes->FindByName(path); match)
            {
                build_index = match->build_index;
            }
        }
        this->start_scene = MakeSceneInfo(std::move(path), build_index);
        this->active_scene = this->start_scene;
    }

    void SceneManager::BeginFrame(Scene& scene, const FrameAdvance& advance)
    {
        this->events.clear();
        if (advance.restarts_play)
        {
            this->CancelRequests();
            this->pending_persistent.clear();
            this->load_count = 0;
            this->active_scene = this->start_scene;
            // 前の再生の中身を、次の再生で使わない。
            this->start_text.clear();
            this->needs_capture = true;
        }
        if (scene.GetId() != this->scene_id)
        {
            // 全体送りで Scene が替わった。中身は、再生を始めたときのシーンに戻っている。
            this->scene_id = scene.GetId();
            this->has_switched = false;
            this->pending_persistent.clear();
            this->active_scene = this->start_scene;
        }
        // 待っている切り替えより前に付ける。同じフレームに切り替えも頼まれたエンティティを残すため。
        this->MarkPendingPersistent(scene);
        this->is_playing = advance.run_play_only;
        // 再生の始まりの知らせは、停止したフレームに届く。停止中の編集を入れるために、進み始めたフレームで取る。
        // 入れ替えを待つあいだの scene は、前の再生の Scene。入れ替わってから取る。
        if (this->needs_capture && this->is_playing && !this->is_scene_pending)
        {
            this->needs_capture = false;
            this->CaptureStartScene(scene);
        }
        if (!this->is_playing || this->pending.empty())
        {
            return;
        }
        this->AdvanceRequests(scene);
    }

    void SceneManager::AdvanceRequests(Scene& scene)
    {
        while (!this->pending.empty())
        {
            Request& front = this->pending.front();
            if (front.operation == nullptr)
            {
                const Request request = this->TakeFrontRequest();
                this->Switch(scene, request);
                continue;
            }
            // 後ろに LoadScene があれば、待ちを終わらせる。ワーカーは待たない。メインスレッドを止めないため。
            const bool is_forced = std::ranges::any_of(this->pending | std::views::drop(1),
                                                       [](const Request& other) { return other.operation == nullptr; });
            if (is_forced)
            {
                Request request = this->TakeFrontRequest();
                if (request.is_preloading)
                {
                    this->preloader->Commit();
                }
                if (!request.file.has_value())
                {
                    request.file = this->ReadScene(request.path);
                }
                if (request.file.has_value() && this->Activate(scene, request, *request.file))
                {
                    request.operation->Complete();
                }
                else
                {
                    request.operation->Fail(std::format("シーンを読めない: {}", request.path));
                }
                continue;
            }
            if (!front.file.has_value())
            {
                if (front.load == nullptr)
                {
                    this->StartDocumentLoad(front);
                    return;
                }
                if (!front.load->is_done.load(std::memory_order_acquire))
                {
                    return;
                }
                if (std::optional<std::string> error = this->ReceiveDocument(front); error.has_value())
                {
                    const Request request = this->TakeFrontRequest();
                    LogError(LOG_CATEGORY, *error);
                    request.operation->Fail(std::move(*error));
                    continue;
                }
            }
            const float preload_progress = front.is_preloading ? this->preloader->GetProgress() : 1.0f;
            front.operation->RaiseProgress(DOCUMENT_PROGRESS + (READY_PROGRESS - DOCUMENT_PROGRESS) *
                                                                   std::clamp(preload_progress, 0.0f, 1.0f));
            if (preload_progress < 1.0f || !front.operation->IsSceneActivationAllowed())
            {
                return;
            }
            Request request = this->TakeFrontRequest();
            if (request.is_preloading)
            {
                this->preloader->Commit();
            }
            if (this->Activate(scene, request, *request.file))
            {
                request.operation->Complete();
            }
            else
            {
                request.operation->Fail(std::format("シーンを読めない: {}", request.path));
            }
        }
    }

    SceneManager::Request SceneManager::TakeFrontRequest()
    {
        // 行う前に外す。例外が外へ出ても、同じ依頼をくり返さないため。
        Request request = std::move(this->pending.front());
        this->pending.erase(this->pending.begin());
        // 失敗した回も数える。印の値が、読み込みごとに違うようにするため。
        ++this->load_count;
        return request;
    }

    void SceneManager::CancelRequests()
    {
        bool is_preloading = false;
        for (Request& request : this->pending)
        {
            is_preloading |= request.is_preloading;
            if (request.operation != nullptr)
            {
                request.operation->Cancel();
            }
        }
        // ワーカーは最後まで読む。結果は、状態と一緒に消える。
        this->pending.clear();
        if (is_preloading)
        {
            this->preloader->Cancel();
        }
    }

    SceneReadSources SceneManager::MakeReadSources() const
    {
        if (this->sources.make_read_sources)
        {
            return this->sources.make_read_sources();
        }
        return SceneReadSources{this->sources.scenes, this->sources.prefabs, this->sources.scripts};
    }

    bool SceneManager::UsesStartText(std::string_view path) const
    {
        // 最初のシーンは、保存していない変更を失わないように、再生を始めたときの中身から作る。
        return !this->start_text.empty() && EqualsIgnoreCase(path, this->start_scene.path);
    }

    void SceneManager::StartDocumentLoad(Request& request)
    {
        request.load = std::make_shared<DocumentLoad>();
        request.load->path = request.path;
        request.load->sources = this->MakeReadSources();
        if (this->UsesStartText(request.path))
        {
            request.load->start_text = this->start_text;
        }
        RunDocumentLoad(request.load).Forget();
    }

    std::optional<std::string> SceneManager::ReceiveDocument(Request& request)
    {
        const std::shared_ptr<DocumentLoad> load = std::move(request.load);
        request.load = nullptr;
        if (!load->file.has_value())
        {
            return std::move(load->error);
        }
        std::vector<AssetRef> references;
        if (std::optional<std::string> error =
                this->VerifyScene(*load->file, request.path, this->preloader != nullptr ? &references : nullptr);
            error.has_value())
        {
            return error;
        }
        request.file = std::move(load->file);
        if (this->preloader != nullptr)
        {
            this->preloader->Begin(references);
            request.is_preloading = true;
        }
        return std::nullopt;
    }

    bool SceneManager::HasSwitched(const Scene& scene) const noexcept
    {
        return this->has_switched && scene.GetId() == this->scene_id;
    }

    void SceneManager::SetScenePending(bool is_pending) noexcept
    {
        this->is_scene_pending = is_pending;
    }

    void SceneManager::CaptureStartScene(Scene& scene)
    {
        this->start_text.clear();
        // 一覧に無いシーンは LoadScene で読めないので、取っても使わない。
        if (this->start_contents != StartSceneContents::Captured || this->start_scene.build_index < 0)
        {
            return;
        }
        auto text = WriteSceneYaml(scene);
        if (!text)
        {
            LogError(LOG_CATEGORY,
                     std::format("再生を始めたときのシーンを書き出せない。読み直しは、ファイルを使う: {}: {}",
                                 this->start_scene.path, text.error().message));
            return;
        }
        this->start_text = std::move(*text);
    }

    uint32_t SceneManager::GetSwitchCount() const noexcept
    {
        return this->switch_count;
    }

    std::optional<Asset::SceneFileData> SceneManager::ReadScene(std::string_view path) const
    {
        const bool uses_start_text = this->UsesStartText(path);
        auto file =
            ReadSceneDocument(SceneReadSources{this->sources.scenes, this->sources.prefabs, this->sources.scripts},
                              path, uses_start_text ? &this->start_text : nullptr);
        if (!file)
        {
            LogError(LOG_CATEGORY, file.error());
            return std::nullopt;
        }
        if (const std::optional<std::string> error = this->VerifyScene(*file, path, nullptr); error.has_value())
        {
            LogError(LOG_CATEGORY, *error);
            return std::nullopt;
        }
        return std::move(*file);
    }

    std::optional<std::string> SceneManager::VerifyScene(const Asset::SceneFileData& file, std::string_view path,
                                                         std::vector<AssetRef>* references) const
    {
        try
        {
            // 今のシーンを消す前に、作れることまで確かめる。BuildWorld は、失敗すると作りかけを残すため。
            // ワーカーでは作らない。エンティティには、メインスレッドだけが触るため。
            Scene trial;
            if (const auto built = BuildWorld(trial, file); !built)
            {
                return std::format("シーンを読めない: {}（{} 行目）: {}", path, built.error().line,
                                   built.error().message);
            }
            if (references != nullptr)
            {
                *references = CollectAssetReferences(trial);
            }
            return std::nullopt;
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            return std::format("シーンを読む途中で例外が起きた: {}: {}", path,
                               DescribeException(std::current_exception()));
        }
    }

    bool SceneManager::Build(Scene& scene, const Asset::SceneFileData& file, std::string_view path) const
    {
        try
        {
            const auto built = BuildWorld(scene, file);
            if (!built)
            {
                LogError(LOG_CATEGORY, std::format("シーンを読めない: {}（{} 行目）: {}", path, built.error().line,
                                                   built.error().message));
            }
            return built.has_value();
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            LogError(LOG_CATEGORY, std::format("シーンを読む途中で例外が起きた: {}: {}", path,
                                               DescribeException(std::current_exception())));
            return false;
        }
    }

    void SceneManager::MarkPendingPersistent(Scene& scene)
    {
        for (const Guid& guid : this->pending_persistent)
        {
            if (const std::optional<Entity> entity = scene.FindEntity(guid); entity.has_value())
            {
                MarkPersistentRoot(*entity);
            }
        }
        this->pending_persistent.clear();
    }

    void SceneManager::DestroyRoots(Scene& scene)
    {
        // 消すと根の並びが変わるので、写してから消す。
        const std::span<const Guid> current = scene.GetRootGuids();
        this->roots.assign(current.begin(), current.end());
        for (const Guid& guid : this->roots)
        {
            // 印は根と子孫で同じなので、根だけを見る。
            if (const std::optional<Entity> entity = scene.FindEntity(guid);
                entity.has_value() && !IsPersistent(*entity))
            {
                scene.DestroyEntity(*entity);
            }
        }
    }

    void SceneManager::Switch(Scene& scene, const Request& request)
    {
        std::optional<Asset::SceneFileData> file = this->ReadScene(request.path);
        if (file.has_value())
        {
            static_cast<void>(this->Activate(scene, request, *file));
        }
    }

    bool SceneManager::Activate(Scene& scene, const Request& request, Asset::SceneFileData& file)
    {
        // 残すエンティティの GUID は変えずに、読む方を付け直す。これから消すエンティティとの重なりは数えない。
        const std::vector<Asset::GuidRemap> remaps = Asset::RemapSceneGuids(
            file,
            [&scene](const Guid& guid) {
                const std::optional<Entity> entity = scene.FindEntity(guid);
                return entity.has_value() && IsPersistent(*entity);
            },
            this->load_count);

        this->DestroyRoots(scene);
        // 新しいシーンを作ったあとでは、同じ GUID の新しいエンティティと区別できない。
        ClearDeadRefsOfPersistent(scene);
        // 同じ GUID のエンティティが戻る前に消す。残すと、物理が前の体を動かしたと見なし、速度を残すため。
        if (PhysicsScene* physics = scene.GetPhysicsScene(); physics != nullptr)
        {
            physics->RemoveDestroyedBodies(scene);
        }
        // 設定のドキュメントが無いシーンで、前のシーンの値を残さない。
        scene.SetRenderSettings(RenderSettings{});
        if (!this->Build(scene, file, request.path))
        {
            this->DestroyRoots(scene);
            return false;
        }
        // Sun Source は GUID から作る fileID で持つので、付け直した GUID に合わせる。
        RenderSettings settings = scene.GetRenderSettings();
        const auto sun = std::ranges::find_if(remaps, [&settings](const Asset::GuidRemap& remap) {
            return settings.sun_file_id != 0 && EntityFileId(remap.from) == settings.sun_file_id;
        });
        if (sun != remaps.end())
        {
            settings.sun_file_id = EntityFileId(sun->to);
            scene.SetRenderSettings(settings);
        }
        for (const Asset::SceneDocumentData& document : file.documents)
        {
            if (!document.entity_guid.has_value())
            {
                continue;
            }
            const std::optional<Guid> guid = Guid::Parse(*document.entity_guid);
            std::optional<Entity> entity = guid.has_value() ? scene.FindEntity(*guid) : std::nullopt;
            if (entity.has_value() && !entity->Has<SceneMembership>())
            {
                entity->Add<SceneMembership>(SceneMembership{.load_index = this->load_count});
            }
        }
        // 最初のフレームの Initialization で、単位行列を読ませない。
        UpdateTransforms(scene);

        this->events.push_back(SceneEvent{SceneEventType::Unloaded, this->active_scene});
        this->active_scene = MakeSceneInfo(request.path, request.build_index);
        this->events.push_back(SceneEvent{SceneEventType::Loaded, this->active_scene});
        ++this->switch_count;
        this->has_switched = true;
        return true;
    }
}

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

        // 残っているエンティティの、消えたエンティティへの参照を空にする。閉じたシーンを読み直すと、同じ GUID の
        // エンティティが戻る。その前に呼んで、ほかのシーンの参照が新しい方を指さないようにする。
        void ClearDeadRefs(Scene& scene)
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

            // 来たシーンの印の無いエンティティも見る。
            scene.ForEach<EntityInfo>([&](Entity entity) {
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

        // Sun Source は GUID から作る fileID で持つので、付け直した GUID に合わせる。
        void RemapSunSource(RenderSettings& settings, const std::vector<Asset::GuidRemap>& remaps)
        {
            const auto sun = std::ranges::find_if(remaps, [&settings](const Asset::GuidRemap& remap) {
                return settings.sun_file_id != 0 && EntityFileId(remap.from) == settings.sun_file_id;
            });
            if (sun != remaps.end())
            {
                settings.sun_file_id = EntityFileId(sun->to);
            }
        }

        // file が書いたエンティティのうち、scene にあるものを function へ渡す。
        template <typename Function>
        void ForEachFileEntity(Scene& scene, const Asset::SceneFileData& file, Function&& function)
        {
            for (const Asset::SceneDocumentData& document : file.documents)
            {
                if (!document.entity_guid.has_value())
                {
                    continue;
                }
                const std::optional<Guid> guid = Guid::Parse(*document.entity_guid);
                // 親を消すと子孫も消えるので、1 つずつ探し直す。
                if (std::optional<Entity> entity = guid.has_value() ? scene.FindEntity(*guid) : std::nullopt;
                    entity.has_value())
                {
                    function(*entity);
                }
            }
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

    void SceneManager::LoadScene(std::string_view name_or_path, LoadSceneMode mode)
    {
        if (auto match = FindListedScene(this->is_playing, this->sources.build_scenes, name_or_path))
        {
            this->AddLoadRequest(std::move(*match), mode, nullptr);
        }
    }

    void SceneManager::LoadScene(int32_t build_index, LoadSceneMode mode)
    {
        if (auto match = FindListedScene(this->is_playing, this->sources.build_scenes, build_index))
        {
            this->AddLoadRequest(std::move(*match), mode, nullptr);
        }
    }

    std::shared_ptr<SceneLoadOperation> SceneManager::LoadSceneAsync(std::string_view name_or_path, LoadSceneMode mode)
    {
        auto match = FindListedScene(this->is_playing, this->sources.build_scenes, name_or_path);
        if (!match)
        {
            return nullptr;
        }
        auto operation = std::make_shared<SceneLoadOperation>();
        this->AddLoadRequest(std::move(*match), mode, operation);
        return operation;
    }

    std::shared_ptr<SceneLoadOperation> SceneManager::LoadSceneAsync(int32_t build_index, LoadSceneMode mode)
    {
        auto match = FindListedScene(this->is_playing, this->sources.build_scenes, build_index);
        if (!match)
        {
            return nullptr;
        }
        auto operation = std::make_shared<SceneLoadOperation>();
        this->AddLoadRequest(std::move(*match), mode, operation);
        return operation;
    }

    void SceneManager::AddLoadRequest(Asset::BuildSceneMatch match, LoadSceneMode mode,
                                      std::shared_ptr<SceneLoadOperation> operation)
    {
        // 頼まれたときに番号を決める。読み込み中のシーンも、一覧で見分けられるようにするため。
        // 失敗した回も数える。印の値が、読み込みごとに違うようにするため。
        const uint32_t load_index = ++this->load_count;
        LoadedScene row;
        row.info = MakeSceneInfo(match.path, match.build_index);
        row.info.handle = load_index;
        row.info.is_loaded = false;
        // 呼び出しの引数が、一覧の行の文字列を指していることがある。行を足したあとは、match だけを読む。
        this->scenes.push_back(std::move(row));
        this->pending.push_back(Request{.path = std::move(match.path),
                                        .build_index = match.build_index,
                                        .load_index = load_index,
                                        .mode = mode,
                                        .operation = std::move(operation)});
    }

    std::shared_ptr<SceneLoadOperation> SceneManager::UnloadSceneAsync(Scene& scene, const SceneInfo& target)
    {
        // target は、一覧の行を指していることがある。
        const uint32_t handle = target.handle;
        if (!this->is_playing)
        {
            LogWarning(LOG_CATEGORY, std::format("再生していないので、シーンを閉じない: {}", target.name));
            return nullptr;
        }
        const size_t index = this->FindSceneRow(handle);
        if (index == this->scenes.size())
        {
            LogError(LOG_CATEGORY, std::format("もう閉じたシーンは、閉じられない: {}", target.name));
            return nullptr;
        }
        // 読み込み中か、閉じる依頼をもう受けている。
        if (!this->scenes[index].info.is_loaded)
        {
            return nullptr;
        }
        // 最後の 1 つかどうかは、ここで決める。読み込み中と、閉じている途中のシーンは数えない。
        size_t next = this->scenes.size();
        for (size_t other = 0; other < this->scenes.size() && next == this->scenes.size(); ++other)
        {
            if (other != index && this->scenes[other].info.is_loaded)
            {
                next = other;
            }
        }
        if (next == this->scenes.size())
        {
            LogWarning(LOG_CATEGORY, std::format("最後の 1 つのシーンは、閉じられない: {}", target.name));
            return nullptr;
        }
        // 閉じ終えるまで、行は一覧に残す。
        this->scenes[index].info.is_loaded = false;
        if (index == this->active_index)
        {
            // このあと同じフレームで作る物を、残るシーンに入れる。
            this->ChangeActiveScene(scene, next);
        }
        auto operation = std::make_shared<SceneLoadOperation>();
        Request request;
        request.operation = operation;
        request.unload_handle = handle;
        this->pending.push_back(std::move(request));
        return operation;
    }

    bool SceneManager::SetActiveScene(Scene& scene, const SceneInfo& target)
    {
        if (!this->is_playing)
        {
            LogWarning(LOG_CATEGORY, std::format("再生していないので、今のシーンを替えない: {}", target.name));
            return false;
        }
        const size_t index = this->FindSceneRow(target.handle);
        // 読み込み中と、閉じている途中のシーンは、is_loaded が偽。閉じる依頼は取り消さない。
        if (index == this->scenes.size() || !this->scenes[index].info.is_loaded || index == this->active_index)
        {
            return false;
        }
        this->ChangeActiveScene(scene, index);
        return true;
    }

    std::optional<uint32_t> SceneManager::FindLoadedScene(std::string_view path) const
    {
        const LoadedScene* found = nullptr;
        for (const LoadedScene& row : this->scenes)
        {
            // 同じ数なら後の方。後の方が付け直さずに済んだなら、先の方の元の GUID のエンティティは、もう無い。
            if (row.info.is_loaded && EqualsIgnoreCase(row.info.path, path) &&
                (found == nullptr || row.remapped_count <= found->remapped_count))
            {
                found = &row;
            }
        }
        return found == nullptr ? std::nullopt : std::optional<uint32_t>(found->info.handle);
    }

    const RenderSettings& SceneManager::GetRenderSettings(const Scene& scene, uint32_t handle) const
    {
        const size_t index = this->FindSceneRow(handle);
        Check(index < this->scenes.size(), "環境の設定を読むシーンの行が、一覧に無い");
        return index == this->active_index ? scene.GetRenderSettings() : this->scenes[index].settings;
    }

    void SceneManager::SetRenderSettings(Scene& scene, uint32_t handle, const RenderSettings& settings)
    {
        const size_t index = this->FindSceneRow(handle);
        Check(index < this->scenes.size(), "環境の設定を書くシーンの行が、一覧に無い");
        if (index == this->active_index)
        {
            scene.SetRenderSettings(settings);
            return;
        }
        this->scenes[index].settings = settings;
    }

    void SceneManager::ChangeActiveScene(Scene& scene, size_t index)
    {
        // 印の無いものは、今のシーンの物として扱う。替える前に印を付けて、前のシーンの物のままにする。
        scene.AssignUnmarked(this->scenes[this->active_index].info.handle);
        this->scenes[this->active_index].settings = scene.GetRenderSettings();
        this->active_index = index;
        scene.SetRenderSettings(this->scenes[index].settings);
    }

    size_t SceneManager::FindSceneRow(uint32_t handle) const noexcept
    {
        size_t index = 0;
        while (index < this->scenes.size() && this->scenes[index].info.handle != handle)
        {
            ++index;
        }
        return index;
    }

    void SceneManager::RemoveSceneRow(uint32_t handle)
    {
        const size_t index = this->FindSceneRow(handle);
        if (index == this->scenes.size())
        {
            return;
        }
        this->scenes.erase(this->scenes.begin() + static_cast<std::ptrdiff_t>(index));
        if (index < this->active_index)
        {
            --this->active_index;
        }
    }

    uint32_t SceneManager::GetSceneCount() const noexcept
    {
        return static_cast<uint32_t>(this->scenes.size());
    }

    const SceneInfo* SceneManager::GetSceneAt(uint32_t index) const noexcept
    {
        return index < this->scenes.size() ? &this->scenes[index].info : nullptr;
    }

    void SceneManager::ResetScenes()
    {
        this->scenes.clear();
        LoadedScene start;
        start.info = this->start_scene;
        this->scenes.push_back(std::move(start));
        // 待っている読み込みは、列に残っている。その行も残す。
        for (const Request& request : this->pending)
        {
            if (request.unload_handle.has_value())
            {
                continue;
            }
            LoadedScene row;
            row.info = MakeSceneInfo(request.path, request.build_index);
            row.info.handle = request.load_index;
            row.info.is_loaded = false;
            this->scenes.push_back(std::move(row));
        }
        this->active_index = 0;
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
        return this->scenes[this->active_index].info;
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
        this->ResetScenes();
    }

    void SceneManager::BeginFrame(Scene& scene, const FrameAdvance& advance)
    {
        this->events.clear();
        if (advance.restarts_play)
        {
            this->CancelRequests();
            this->pending_persistent.clear();
            this->load_count = 0;
            this->ResetScenes();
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
            this->ResetScenes();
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
            if (front.unload_handle.has_value())
            {
                // allowSceneActivation は見ない。閉じる依頼は、自分では待たない。
                const Request request = this->TakeFrontRequest();
                this->Unload(scene, *request.unload_handle);
                request.operation->Complete();
                continue;
            }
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
                    this->RemoveSceneRow(request.load_index);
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
                    this->RemoveSceneRow(request.load_index);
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
                this->RemoveSceneRow(request.load_index);
                request.operation->Fail(std::format("シーンを読めない: {}", request.path));
            }
        }
    }

    SceneManager::Request SceneManager::TakeFrontRequest()
    {
        // 行う前に外す。例外が外へ出ても、同じ依頼をくり返さないため。
        Request request = std::move(this->pending.front());
        this->pending.erase(this->pending.begin());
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
        PreloadTargets targets;
        if (std::optional<std::string> error =
                this->VerifyScene(*load->file, request.path, this->preloader != nullptr ? &targets : nullptr);
            error.has_value())
        {
            return error;
        }
        request.file = std::move(load->file);
        if (this->preloader != nullptr)
        {
            this->preloader->Begin(targets.references, targets.shapes);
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
                                                         PreloadTargets* targets) const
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
            if (targets != nullptr)
            {
                targets->references = CollectAssetReferences(trial);
                targets->shapes = CollectMeshShapeRequests(trial);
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
        if (!file.has_value() || !this->Activate(scene, request, *file))
        {
            this->RemoveSceneRow(request.load_index);
        }
    }

    bool SceneManager::Activate(Scene& scene, const Request& request, Asset::SceneFileData& file)
    {
        if (request.mode == LoadSceneMode::Additive)
        {
            return this->ActivateAdditive(scene, request, file);
        }
        // 残すエンティティの GUID は変えずに、読む方を付け直す。これから消すエンティティとの重なりは数えない。
        const std::vector<Asset::GuidRemap> remaps = Asset::RemapSceneGuids(
            file,
            [&scene](const Guid& guid) {
                const std::optional<Entity> entity = scene.FindEntity(guid);
                return entity.has_value() && IsPersistent(*entity);
            },
            request.load_index);

        this->DestroyRoots(scene);
        // 新しいシーンを作ったあとでは、同じ GUID の新しいエンティティと区別できない。
        ClearDeadRefs(scene);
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
        RenderSettings settings = scene.GetRenderSettings();
        RemapSunSource(settings, remaps);
        scene.SetRenderSettings(settings);
        ForEachFileEntity(scene, file, [&request](Entity entity) {
            if (!entity.Has<SceneMembership>())
            {
                entity.Add<SceneMembership>(SceneMembership{.load_index = request.load_index});
            }
        });
        // 最初のフレームの Initialization で、単位行列を読ませない。
        UpdateTransforms(scene);

        // 読んだシーンより前の行は、どれも閉じた。閉じている途中の行も消える。その依頼は、あとで終わりにするだけになる。
        // 後ろの行は、まだ行っていない依頼の物なので残す。
        const size_t loaded = this->FindSceneRow(request.load_index);
        Check(loaded < this->scenes.size(), "読んだシーンの行が、一覧に無い");
        for (size_t index = 0; index < loaded; ++index)
        {
            SceneInfo closed = std::move(this->scenes[index].info);
            closed.is_loaded = false;
            this->events.push_back(SceneEvent{SceneEventType::Unloaded, std::move(closed)});
        }
        this->scenes.erase(this->scenes.begin(), this->scenes.begin() + static_cast<std::ptrdiff_t>(loaded));
        this->active_index = 0;
        this->scenes.front().info.is_loaded = true;
        this->scenes.front().remapped_count = static_cast<uint32_t>(remaps.size());
        this->events.push_back(SceneEvent{SceneEventType::Loaded, this->scenes.front().info});
        ++this->switch_count;
        this->has_switched = true;
        return true;
    }

    bool SceneManager::ActivateAdditive(Scene& scene, const Request& request, Asset::SceneFileData& file)
    {
        // 今いるエンティティは、どれも残る。GUID が重なれば、読む方を付け直す。
        const std::vector<Asset::GuidRemap> remaps = Asset::RemapSceneGuids(
            file, [&scene](const Guid& guid) { return scene.FindEntity(guid).has_value(); }, request.load_index);

        // Build は、読むシーンの設定を Scene に書く。今のシーンの設定は、控えておいて戻す。
        const RenderSettings active_settings = scene.GetRenderSettings();
        scene.SetRenderSettings(RenderSettings{});
        if (!this->Build(scene, file, request.path))
        {
            // 重なりは先に無くしたので、ここで見つかるのは作りかけだけ。ほかのシーンの物は消えない。
            ForEachFileEntity(scene, file, [&scene](Entity entity) { scene.DestroyEntity(entity); });
            scene.SetRenderSettings(active_settings);
            return false;
        }
        RenderSettings settings = scene.GetRenderSettings();
        RemapSunSource(settings, remaps);
        scene.SetRenderSettings(active_settings);
        ForEachFileEntity(scene, file, [&request](Entity entity) {
            if (!entity.Has<SceneMembership>())
            {
                entity.Add<SceneMembership>(SceneMembership{.load_index = request.load_index});
            }
        });
        // 最初のフレームの Initialization で、単位行列を読ませない。
        UpdateTransforms(scene);

        const size_t index = this->FindSceneRow(request.load_index);
        Check(index < this->scenes.size(), "読んだシーンの行が、一覧に無い");
        LoadedScene& row = this->scenes[index];
        row.settings = settings;
        row.remapped_count = static_cast<uint32_t>(remaps.size());
        row.info.is_loaded = true;
        this->events.push_back(SceneEvent{SceneEventType::Loaded, row.info});
        // 描画の履歴と、使わないモデルは捨てない。切り替えの回数は、重ねない切り替えだけを数える。
        // GUID が重なって当てられない編集の命令は、断らずに捨てさせる。
        this->has_switched = true;
        return true;
    }

    void SceneManager::Unload(Scene& scene, uint32_t handle)
    {
        const size_t index = this->FindSceneRow(handle);
        // 前の重ねない切り替えが先に閉じたか、全体送りで一覧が始めのシーンに戻った。
        if (index == this->scenes.size() || this->scenes[index].info.is_loaded)
        {
            return;
        }
        // 消すと根の並びが変わるので、写してから消す。
        const std::span<const Guid> current = scene.GetRootGuids();
        this->roots.assign(current.begin(), current.end());
        for (const Guid& guid : this->roots)
        {
            // 印は根と子孫で同じなので、根だけを見る。閉じるシーンの物には、頼まれたときまでに印が付いている。
            // 印の無い根は今のシーンの物、切り替えで消さない印は、どの handle とも合わない。
            if (const std::optional<Entity> entity = scene.FindEntity(guid);
                entity.has_value() && entity->Has<SceneMembership>() &&
                entity->Read<SceneMembership>().load_index == handle)
            {
                scene.DestroyEntity(*entity);
            }
        }
        ClearDeadRefs(scene);
        // 同じフレームに同じ GUID で読み直したとき、前の体の速度を残さない。
        if (PhysicsScene* physics = scene.GetPhysicsScene(); physics != nullptr)
        {
            physics->RemoveDestroyedBodies(scene);
        }
        this->events.push_back(SceneEvent{SceneEventType::Unloaded, std::move(this->scenes[index].info)});
        this->scenes.erase(this->scenes.begin() + static_cast<std::ptrdiff_t>(index));
        // 今のシーンは、頼まれたときに替え終えている。
        if (index < this->active_index)
        {
            --this->active_index;
        }
        this->has_switched = true;
    }
}

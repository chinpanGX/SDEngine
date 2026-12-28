#include "pch.h"
#include "Scene/SceneManager.h"

#include <cctype>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <new>
#include <utility>

#include <nlohmann/json.hpp>

#include "Asset/SceneGuidRemap.h"
#include "Core/Log.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/TerminateHandler.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/RenderSettings.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneMembership.h"
#include "Scene/SceneWriter.h"
#include "Scene/TransformSystem.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Scene";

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
        if (!this->is_playing)
        {
            LogWarning(LOG_CATEGORY, std::format("再生していないので、シーンを切り替えない: {}", name_or_path));
            return;
        }
        if (this->sources.build_scenes == nullptr)
        {
            LogError(LOG_CATEGORY,
                     std::format("書き出すシーンの一覧が無いので、シーンを切り替えない: {}", name_or_path));
            return;
        }
        auto match = this->sources.build_scenes->FindByName(name_or_path);
        if (!match)
        {
            LogError(LOG_CATEGORY, match.error());
            return;
        }
        this->pending.push_back(Request{std::move(match->path), match->build_index});
    }

    void SceneManager::LoadScene(int32_t build_index)
    {
        if (!this->is_playing)
        {
            LogWarning(LOG_CATEGORY, std::format("再生していないので、シーンを切り替えない: {}", build_index));
            return;
        }
        if (this->sources.build_scenes == nullptr)
        {
            LogError(LOG_CATEGORY,
                     std::format("書き出すシーンの一覧が無いので、シーンを切り替えない: {}", build_index));
            return;
        }
        auto match = this->sources.build_scenes->FindByIndex(build_index);
        if (!match)
        {
            LogError(LOG_CATEGORY, match.error());
            return;
        }
        this->pending.push_back(Request{std::move(match->path), match->build_index});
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
            this->pending.clear();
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
        this->running.clear();
        this->running.swap(this->pending);
        for (const Request& request : this->running)
        {
            this->Switch(scene, request);
        }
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
        // ファイルを読む関数の境目。想定外の例外（ryml、nlohmann、標準ライブラリ、読む元の関数）は、ここで捕まえる。
        try
        {
            // 最初のシーンは、保存していない変更を失わないように、再生を始めたときの中身から作る。
            const bool uses_start_text = !this->start_text.empty() && EqualsIgnoreCase(path, this->start_scene.path);
            const std::optional<std::string> file_text =
                uses_start_text || !this->sources.scenes ? std::optional<std::string>() : this->sources.scenes(path);
            if (!uses_start_text && !file_text.has_value())
            {
                LogError(LOG_CATEGORY, std::format("シーンのファイルを読めない: {}", path));
                return std::nullopt;
            }
            auto file = Asset::ParseSceneYaml(uses_start_text ? this->start_text : *file_text, this->sources.prefabs,
                                              this->sources.scripts);
            if (!file)
            {
                LogError(LOG_CATEGORY, std::format("シーンを読めない: {}（{} 行目）: {}", path, file.error().line,
                                                   file.error().message));
                return std::nullopt;
            }
            // 今のシーンを消す前に、作れることまで確かめる。BuildWorld は、失敗すると作りかけを残すため。
            Scene trial;
            if (const auto built = BuildWorld(trial, *file); !built)
            {
                LogError(LOG_CATEGORY, std::format("シーンを読めない: {}（{} 行目）: {}", path, built.error().line,
                                                   built.error().message));
                return std::nullopt;
            }
            return std::move(*file);
        }
        catch (const std::bad_alloc&)
        {
            throw;
        }
        catch (...)
        {
            LogError(LOG_CATEGORY, std::format("シーンを読む途中で例外が起きた: {}: {}", path,
                                               DescribeException(std::current_exception())));
            return std::nullopt;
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
        // 失敗した回も数える。印の値が、読み込みごとに違うようにするため。
        ++this->load_count;
        std::optional<Asset::SceneFileData> file = this->ReadScene(request.path);
        if (!file.has_value())
        {
            return;
        }
        // 残すエンティティの GUID は変えずに、読む方を付け直す。これから消すエンティティとの重なりは数えない。
        const std::vector<Asset::GuidRemap> remaps = Asset::RemapSceneGuids(
            *file,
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
        if (!this->Build(scene, *file, request.path))
        {
            this->DestroyRoots(scene);
            return;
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
        for (const Asset::SceneDocumentData& document : file->documents)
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
    }
}

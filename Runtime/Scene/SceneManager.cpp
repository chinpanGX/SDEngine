#include "pch.h"
#include "Scene/SceneManager.h"

#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <new>
#include <utility>

#include "Core/Log.h"
#include "Core/TerminateHandler.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/RenderSettings.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneMembership.h"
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

        [[nodiscard]] SceneInfo MakeSceneInfo(std::string path, int32_t build_index)
        {
            SceneInfo info;
            info.name = GetSceneName(path);
            info.path = std::move(path);
            info.build_index = build_index;
            return info;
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

    void SceneManager::SetStartScene(std::string path)
    {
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
            this->load_count = 0;
            this->active_scene = this->start_scene;
        }
        if (scene.GetId() != this->scene_id)
        {
            // 全体送りで Scene が替わった。中身は、再生を始めたときのシーンに戻っている。
            this->scene_id = scene.GetId();
            this->active_scene = this->start_scene;
        }
        this->is_playing = advance.run_play_only;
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

    uint32_t SceneManager::GetSwitchCount() const noexcept
    {
        return this->switch_count;
    }

    std::optional<Asset::SceneFileData> SceneManager::ReadScene(const std::string& path) const
    {
        // ファイルを読む関数の境目。想定外の例外（ryml、nlohmann、標準ライブラリ、読む元の関数）は、ここで捕まえる。
        try
        {
            const std::optional<std::string> text =
                this->sources.scenes ? this->sources.scenes(path) : std::optional<std::string>();
            if (!text.has_value())
            {
                LogError(LOG_CATEGORY, std::format("シーンのファイルを読めない: {}", path));
                return std::nullopt;
            }
            auto file = Asset::ParseSceneYaml(*text, this->sources.prefabs, this->sources.scripts);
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

    bool SceneManager::Build(Scene& scene, const Asset::SceneFileData& file, const std::string& path) const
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

    void SceneManager::DestroyRoots(Scene& scene)
    {
        // 消すと根の並びが変わるので、写してから消す。
        const std::span<const Guid> current = scene.GetRootGuids();
        this->roots.assign(current.begin(), current.end());
        for (const Guid& guid : this->roots)
        {
            if (const std::optional<Entity> entity = scene.FindEntity(guid); entity.has_value())
            {
                scene.DestroyEntity(*entity);
            }
        }
    }

    void SceneManager::Switch(Scene& scene, const Request& request)
    {
        // 失敗した回も数える。印の値が、読み込みごとに違うようにするため。
        ++this->load_count;
        const std::optional<Asset::SceneFileData> file = this->ReadScene(request.path);
        if (!file.has_value())
        {
            return;
        }

        this->DestroyRoots(scene);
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
    }
}

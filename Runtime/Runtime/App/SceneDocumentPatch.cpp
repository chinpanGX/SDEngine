#include "Runtime/App/SceneDocumentPatch.h"

#include <algorithm>
#include <cstdint>
#include <optional>

#include <nlohmann/json.hpp>

#include "Scene/RenderSettings.h"

namespace SDEngine::App
{
    bool ApplySceneDocumentPatch(Scene::Scene& target, Scene::SceneManager& scene_manager,
                                 std::optional<std::string_view> file, const EditorLink::DocPatch& patch)
    {
        const bool has_switched = scene_manager.HasSwitched(target);
        if (!file)
        {
            return has_switched;
        }
        // 切り替えていなければ、始めのシーンのパスが空のことがある。引かずに target へ当てる。
        std::optional<uint32_t> handle;
        if (has_switched)
        {
            handle = scene_manager.FindLoadedScene(*file);
            if (!handle)
            {
                return true;
            }
        }
        // RenderSettings。m_Sun は fileID の整数（{fileID: N} の形も受ける）、強さは数。
        Scene::RenderSettings settings =
            handle ? scene_manager.GetRenderSettings(target, *handle) : target.GetRenderSettings();
        nlohmann::json value = patch.value;
        if (value.is_object() && value.contains("fileID"))
        {
            value = value["fileID"];
        }
        if (!value.is_number())
        {
            return false;
        }
        if (patch.path == "RenderSettings.m_Sun")
        {
            settings.sun_file_id = value.get<int64_t>();
        }
        else if (patch.path == "RenderSettings.m_AmbientIntensity")
        {
            settings.ambient_intensity = std::clamp(value.get<float>(), 0.0f, Scene::MAX_AMBIENT_INTENSITY);
        }
        else if (patch.path == "RenderSettings.m_ReflectionIntensity")
        {
            settings.reflection_intensity = std::clamp(value.get<float>(), 0.0f, Scene::MAX_REFLECTION_INTENSITY);
        }
        else
        {
            return false;
        }
        if (handle)
        {
            scene_manager.SetRenderSettings(target, *handle, settings);
        }
        else
        {
            target.SetRenderSettings(settings);
        }
        return true;
    }
} // namespace SDEngine::App

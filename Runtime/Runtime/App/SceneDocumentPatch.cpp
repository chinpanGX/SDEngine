#include "Runtime/App/SceneDocumentPatch.h"

#include <algorithm>
#include <cctype>
#include <cstdint>

#include <nlohmann/json.hpp>

#include "Scene/RenderSettings.h"

namespace SDEngine::App
{
    namespace
    {
        // Windows のファイルのパスは、大文字と小文字を区別しない。
        [[nodiscard]] bool IsSamePath(std::string_view left, std::string_view right)
        {
            return std::ranges::equal(
                left, right, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
        }
    } // namespace

    bool ApplySceneDocumentPatch(Scene::Scene& target, const Scene::SceneManager& scene_manager,
                                 std::optional<std::string_view> file, const EditorLink::DocPatch& patch)
    {
        const bool has_switched = scene_manager.HasSwitched(target);
        if (!file)
        {
            return has_switched;
        }
        if (has_switched && !IsSamePath(*file, scene_manager.GetActiveScene().path))
        {
            return true;
        }
        // RenderSettings。m_Sun は fileID の整数（{fileID: N} の形も受ける）、強さは数。
        Scene::RenderSettings settings = target.GetRenderSettings();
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
        target.SetRenderSettings(settings);
        return true;
    }
} // namespace SDEngine::App

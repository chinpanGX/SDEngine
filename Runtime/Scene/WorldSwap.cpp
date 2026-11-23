#include "pch.h"
#include "Scene/WorldSwap.h"

namespace SDEngine::Scene
{
    Result<std::unique_ptr<Scene>, SceneLoadError> RebuildFromSceneYaml(std::string_view yaml)
    {
        auto scene = std::make_unique<Scene>();
        if (const auto result = LoadSceneYaml(*scene, yaml); !result)
        {
            return std::unexpected(result.error());
        }
        return scene;
    }
}

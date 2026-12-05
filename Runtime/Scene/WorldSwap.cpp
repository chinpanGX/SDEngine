#include "pch.h"
#include "Scene/WorldSwap.h"

namespace SDEngine::Scene
{
    Result<std::unique_ptr<Scene>, SceneLoadError> RebuildFromSceneYaml(std::string_view yaml,
                                                                        const Asset::PrefabTextSource& prefabs)
    {
        auto scene = std::make_unique<Scene>();
        if (const auto result = LoadSceneYaml(*scene, yaml, prefabs); !result)
        {
            return std::unexpected(result.error());
        }
        return scene;
    }
}

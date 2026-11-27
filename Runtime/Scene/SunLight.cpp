#include "pch.h"
#include "Scene/SunLight.h"

#include "Core/Log.h"
#include "Scene/EntityInfo.h"
#include "Scene/Light.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/TimeOfDay.h"
#include "Scene/TimeOfDaySystem.h"

namespace SDEngine::Scene
{
    namespace
    {
        // Rec.709 の輝度の係数で、Intensity（lux）× Color の明るさを 1 つの値にする。
        float Brightness(const Light& light)
        {
            return light.intensity * (0.2126f * light.color.r + 0.7152f * light.color.g + 0.0722f * light.color.b);
        }
    }

    std::optional<Entity> FindBrightestDirectionalLight(Scene& scene)
    {
        std::optional<Entity> best;
        float best_brightness = 0.0f;
        scene.ForEach<Light>([&](Entity entity) {
            const Light& light = entity.Read<Light>();
            if (!light.enabled || light.type != LightType::Directional)
            {
                return;
            }
            if (entity.Has<EntityInfo>() && !entity.Read<EntityInfo>().is_active)
            {
                return;
            }
            const float brightness = Brightness(light);
            // 厳密に大きいときだけ入れ替える。同じ値なら先に見つけた（追加順で先の）ものが残る。
            if (!best || brightness > best_brightness)
            {
                best = entity;
                best_brightness = brightness;
            }
        });
        return best;
    }

    std::optional<Entity> ResolveSunLight(Scene& scene)
    {
        // Sun Source は GameObject の fileID で持つ。参照先が無い（消えた）、Directional
        // でない、無効なら、最も明るいものにする。
        const int64_t sun_file_id = scene.GetRenderSettings().sun_file_id;
        if (sun_file_id != 0)
        {
            std::optional<Entity> source;
            scene.ForEach<Light>([&](Entity entity) {
                const Light& light = entity.Read<Light>();
                if (source || EntityFileId(entity.GetGuid()) != sun_file_id || !light.enabled ||
                    light.type != LightType::Directional)
                {
                    return;
                }
                if (entity.Has<EntityInfo>() && !entity.Read<EntityInfo>().is_active)
                {
                    return;
                }
                source = entity;
            });
            if (source)
            {
                return source;
            }
        }
        return FindBrightestDirectionalLight(scene);
    }

    void CheckSunSourceMismatch(Scene& scene, SunSourceMismatchState& state)
    {
        bool mismatch = false;
        if (const std::optional<Entity> clock = FindFirstTimeOfDay(scene, state.stack))
        {
            const std::optional<Entity> sun = ResolveSunLight(scene);
            mismatch = sun.has_value() && clock->Read<TimeOfDay>().sun_source.guid != sun->GetGuid();
        }
        if (mismatch && !state.warned)
        {
            LogWarning("TimeOfDay", "Time Of Day の Sun Source が、Lighting の Sun Source "
                                    "と別のライトを指している。空と影は Lighting 側に従う");
        }
        state.warned = mismatch;
    }
}

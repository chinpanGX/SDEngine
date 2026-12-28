#include "pch.h"
#include "Scene/Audio/AudioSystem.h"

#include "Scene/Audio/AudioOutput.h"
#include "Scene/Audio/AudioScene.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    void AudioSystem::Update(SystemContext& context)
    {
        if (context.audio_output == nullptr)
        {
            return;
        }
        Scene& scene = context.scene;
        AudioScene* audio = scene.GetAudioScene();
        // 作ったあとは、部品が全部消えたフレームにも、残った声を消すために進める。
        if (audio != nullptr || scene.HasAny<AudioSource>())
        {
            if (!context.is_playing || context.is_step)
            {
                if (audio != nullptr)
                {
                    audio->HoldVoices();
                }
            }
            else
            {
                audio = &scene.GetOrCreateAudioScene();
                // 作るのも消すのも、部品を回る外で行う。待ちは、Time Scale に関わらない時間で減らす。
                audio->CreateClipEntities(scene);
                audio->Synchronize(scene, *context.audio_output, context.time.unscaled_delta_seconds);
                audio->DestroyFinishedClipEntities(scene);
            }
        }
        // 音は Time Scale に関わらず進める。
        context.audio_output->Advance(context.time.unscaled_delta_seconds);
        if (audio != nullptr)
        {
            audio->CollectFinishedVoices();
        }
    }

    SDENGINE_SYSTEM(AudioSystem, FrameTiming::Presentation, .run_mode = SystemRunMode::Always, .runs_last = true)
}

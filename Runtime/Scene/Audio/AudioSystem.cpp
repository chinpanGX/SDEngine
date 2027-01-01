#include "pch.h"
#include "Scene/Audio/AudioSystem.h"

#include "Audio/AudioEngine.h"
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
        // 鳴っている音が無いフレームとコマ送りでも、読み直した中身を取り込む。次に鳴る音が、初めから新しい値で鳴るようにするため。
        if (context.is_playing)
        {
            context.audio_output->GetMixers().Advance(context.time);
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
                audio->Synchronize(scene, *context.audio_output, context.time);
                audio->DestroyFinishedClipEntities(scene);
            }
        }
        if (context.audio_output->HasEngine())
        {
            Audio::AudioEngine& engine = *context.audio_output->GetOrCreateEngine();
            context.audio_output->GetMixers().Publish(engine);
            // 声を止めるのと同じときに、加工の残りも止める。止めないと、止めたあとも Echo が鳴り続ける。
            engine.SetMixerEffectsPaused(!context.is_playing || context.is_step ||
                                         (audio != nullptr && audio->IsGloballyPaused()));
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

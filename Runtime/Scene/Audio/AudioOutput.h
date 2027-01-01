#pragma once

#include <memory>
#include <span>
#include <vector>

#include "Scene/Audio/AudioMixerControl.h"

namespace SDEngine::Audio
{
    class AudioEngine;
    class IAudioDevice;
}

namespace SDEngine::Scene
{
    // AudioEngine を、初めて要るときに作る持ち主。音の部品が無い実行では、AudioEngine も装置も作らない。
    // 作ったスレッドだけで使う。
    class AudioOutput
    {
      public:
        AudioOutput();
        ~AudioOutput();
        AudioOutput(AudioOutput&&) noexcept;
        AudioOutput& operator=(AudioOutput&&) noexcept;

        // 呼ばなければ、装置を開かない。AudioEngine を作る前に呼ぶ。
        void UseDevice(std::unique_ptr<Audio::IAudioDevice> device);
        [[nodiscard]] bool HasEngine() const noexcept;
        // 初めて呼んだときに作り、装置があれば開く。
        std::shared_ptr<Audio::AudioEngine> GetOrCreateEngine();
        // AudioEngine があれば、フレームに 1 回進める。
        void Advance(float unscaled_delta_seconds);
        // エディタの Mute Audio。オンのあいだ、シーンの音の大きさを 0 にする。位置は進む。
        // Scene が替わっても残る。この出力に直に作った声（試し聞き）には効かない。
        void SetMuted(bool muted) noexcept;
        [[nodiscard]] bool IsMuted() const noexcept;
        // 使っている Audio Mixer の一覧。
        [[nodiscard]] AudioMixerControl& GetMixers() noexcept;
        // テスト用。オンのあいだ、Advance が波形を混ぜて残す。装置があるときは使えない。
        void SetCaptureEnabled(bool enabled);
        // 直前の Advance が混ぜた波形。左右の順。
        [[nodiscard]] std::span<const float> GetLastMix() const noexcept;

      private:
        std::unique_ptr<Audio::IAudioDevice> device;
        std::shared_ptr<Audio::AudioEngine> engine;
        AudioMixerControl mixers;
        std::vector<float> last_mix;
        // 混ぜるフレーム数の、1 フレームに満たない端数。
        double capture_remainder_frames = 0.0;
        bool has_device = false;
        bool is_capturing = false;
        bool is_muted = false;
    };
}

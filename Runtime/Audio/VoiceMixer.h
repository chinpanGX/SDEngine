#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <span>

#include "Audio/AudioVoice.h"
#include "Audio/MixerGraph.h"

namespace SDEngine::Audio
{
    class AudioStream;

    // 枠は、途切れない 1 続きの再生。管理する声と、消えかけの声の分を持つ。
    // シーンの切り替えで全部の声を入れ替えても、足りる数にする。
    inline constexpr uint32_t MAX_VOICE_SLOTS = MAX_VOICES * 2;

    // メインスレッドが、枠 1 つについて音のスレッドに渡す値。
    // generation、samples、stream、frame_count、channel_count、start_position は、同じ generation のあいだ変えない。
    struct VoiceSlotState
    {
        // 0 は、空いた枠。
        uint32_t generation = 0;
        // 波形の先頭。音のスレッドが終わった世代を書くまで、メインスレッドが生かしておく。
        // 少しずつ読む声では nullptr。
        const float* samples = nullptr;
        // 少しずつ読む声の入れ物。波形で持つ声では nullptr。生かしておく決まりは、samples と同じ。
        AudioStream* stream = nullptr;
        uint64_t frame_count = 0;
        uint32_t channel_count = 0;
        // 波形のフレームで数えた位置。
        double start_position = 0.0;
        // 出力の 1 フレームに進む、波形のフレームの数。負なら逆の順。
        double step = 0.0;
        float left_target = 0.0f;
        float right_target = 0.0f;
        // ステレオの左の音を右へ、右の音を左へ出す倍率の目標。
        float left_to_right_target = 0.0f;
        float right_to_left_target = 0.0f;
        bool is_looping = false;
        // 大きさが 0 になってから、位置を止める。
        bool is_paused = false;
        // 大きさが 0 になったら、枠を使い終える。
        bool is_releasing = false;
        // 声を足すグループ。0 なら、出力へ直に足す。同じ generation のあいだも変えてよい。
        uint32_t group_id = 0;
    };

    using VoiceSlotStates = std::array<VoiceSlotState, MAX_VOICE_SLOTS>;

    // メインスレッドが、音のスレッドにまるごと渡す値。声とグループの値を、同じフレームのものにする。
    struct MixState
    {
        VoiceSlotStates slots{};
        std::array<MixerGroupDesc, MAX_MIXER_GROUPS> groups{};
        uint32_t group_count = 0;
        // グループの添字の小さい順。同じグループの中では、掛ける順。
        std::array<MixerEffectDesc, MAX_MIXER_EFFECTS> effects{};
        // effects と同じ並び。入れ物は、音のスレッドがこの値を使い終えるまで、メインスレッドが生かしておく。
        std::array<MixerEffectRunner*, MAX_MIXER_EFFECTS> effect_runners{};
        uint32_t effect_count = 0;
        bool is_effects_paused = false;
        // 渡すたびに増える番号。音のスレッドがどこまで使ったかを、メインスレッドが知るために使う。
        uint64_t serial = 0;
    };

    // 枠を混ぜる処理。音のスレッドが持つ値は、ここだけに置く。
    // Mix と Advance は、同時に 1 つのスレッドだけが呼ぶ。確保、ログ、待ちをしない。
    // GetPosition、SetStartPosition、GetFinishedGeneration は、メインスレッドがいつでも呼べる。
    class VoiceMixer
    {
      public:
        // interleaved を、混ぜた波形で上書きする。合計は -1〜1 に切る。
        void Mix(const MixState& state, std::span<float> interleaved) noexcept;

        // 音を出さずに、位置だけを進める。大きさは、すぐに目標の値にする。加工の残りは捨てる。
        void Advance(const MixState& state, uint64_t frame_count) noexcept;

        // 波形のフレームで数えた、枠の位置。
        [[nodiscard]] double GetPosition(uint32_t slot) const noexcept;

        // 枠を新しい世代で使い始める前に呼ぶ。音のスレッドが使い始める前も、GetPosition
        // が始まりの位置を返すようにする。 前の世代の終わりを GetFinishedGeneration で見たあとにだけ呼ぶ。
        void SetStartPosition(uint32_t slot, double position) noexcept;

        // 枠を使い終えた世代。この値を書いたあと、音のスレッドは、その世代の波形を読まない。
        [[nodiscard]] uint32_t GetFinishedGeneration(uint32_t slot) const noexcept;

        // グループを出た波形の、前に呼んでからの最大値を返し、0 に戻す。メインスレッドがいつでも呼べる。
        // 知らない番号と 0 では 0。Advance は、この値を変えない。
        [[nodiscard]] float TakePeak(uint32_t group_id) noexcept;

      private:
        struct SlotRuntime
        {
            uint32_t generation = 0;
            uint32_t finished_generation = 0;
            double position = 0.0;
            // 少しずつ読む声の、今の周の初めの通しの番号。読む番号は、これに位置の整数の部分を足したもの。
            uint64_t lap_start = 0;
            // 少しずつ読む声が最後に計算できた値。読み終えた波形が尽きたら、消えるまでこの値を使う。
            float held_left = 0.0f;
            float held_right = 0.0f;
            float left_gain = 0.0f;
            float right_gain = 0.0f;
            float left_to_right_gain = 0.0f;
            float right_to_left_gain = 0.0f;
            float left_target = 0.0f;
            float right_target = 0.0f;
            float left_to_right_target = 0.0f;
            float right_to_left_target = 0.0f;
            float left_gain_step = 0.0f;
            float right_gain_step = 0.0f;
            float left_to_right_gain_step = 0.0f;
            float right_to_left_gain_step = 0.0f;
            uint32_t ramp_frames_left = 0;
            // 今、声を足しているグループ。渡された番号と違うあいだは、前のグループのまま消している。
            uint32_t group_id = 0;
        };

        struct SlotShared
        {
            std::atomic<double> position = 0.0;
            std::atomic<uint32_t> finished_generation = 0;
        };

        // 音のスレッドは待てないので、ロックを使う実装では困る。
        static_assert(std::atomic<double>::is_always_lock_free);

        // 位置を波形の中に戻す。少しずつ読む声では、超えた周の分だけ lap_start を進める。
        // 戻り値は、くり返さない声が端を越えて終わったか。
        [[nodiscard]] static bool WrapSlotPosition(SlotRuntime& voice, const VoiceSlotState& state) noexcept;
        // この先の frame_count フレームと、消える分を、読み終えた波形だけで混ぜられるか。
        [[nodiscard]] static bool HasBufferedFrames(const SlotRuntime& voice, const VoiceSlotState& state,
                                                    uint64_t frame_count) noexcept;

        // output が nullptr なら、音を出さない。
        void ProcessSlot(uint32_t slot, const VoiceSlotState& state, float* output, uint64_t frame_count) noexcept;

        // すぐに大きさを 0 にする。
        static void SilenceSlot(SlotRuntime& voice) noexcept;

        MixerGraph graph;
        std::array<SlotRuntime, MAX_VOICE_SLOTS> runtime{};
        std::array<SlotShared, MAX_VOICE_SLOTS> shared{};
    };
}

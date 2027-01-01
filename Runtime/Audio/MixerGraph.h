#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>

#include "Audio/AudioVoice.h"
#include "Audio/LinearRamp.h"
#include "Audio/MixerEffectRunner.h"

namespace SDEngine::Audio
{
    // グループごとに声を足し、大きさを掛けて親へ渡す。VoiceMixer が 1 つ持つ。
    // 確保するのは、作るときだけ。ほかの関数は、音のスレッドが呼ぶ。確保、ログ、待ちをしない。
    class MixerGraph
    {
      public:
        MixerGraph();

        // 区切りを始める。使う入れ物を 0 にし、倍率の目標を groups に合わせる。frame_count は MIX_SEGMENT_FRAMES 以下。
        // 初めて見た番号のグループは、すぐに目標の値にする。ほかは、GAIN_RAMP_FRAMES で直線に変える。
        // effects は、グループの添字の小さい順。同じグループの中では、掛ける順。runners は、effects と同じ並び。
        // どちらも、次の BeginSegment まで生かしておく。is_effects_paused が真のあいだ、加工のあるグループは、
        // 出力を GAIN_RAMP_FRAMES で 0 にしてから、加工を止める。中の音は残り、偽に戻すと続きから鳴る。
        void BeginSegment(std::span<const MixerGroupDesc> groups, uint32_t frame_count,
                          std::span<const MixerEffectDesc> effects = {},
                          std::span<MixerEffectRunner* const> runners = {}, bool is_effects_paused = false) noexcept;

        // 声を足す入れ物の先頭（左右を交互に並べる）。並びに無い番号と 0 では nullptr。BeginSegment のあとに呼ぶ。
        [[nodiscard]] float* FindInput(uint32_t group_id) noexcept;

        // 倍率と加工を掛けて親へ渡し、出力へ足す。output は切らない。長さは frame_count × 2。
        // 加工は、並びの順に掛ける。applies_after_gain が偽のもの、倍率、真のものの順。
        void MixInto(std::span<float> output) noexcept;

        // 音を出さないとき。倍率を、すぐに groups の値にする。最大値は変えない。
        // 加工の残りは捨てる。聞こえない音を計算しないため。
        void SnapGains(std::span<const MixerGroupDesc> groups, std::span<const MixerEffectDesc> effects = {},
                       std::span<MixerEffectRunner* const> runners = {}, bool is_effects_paused = false) noexcept;

        // グループを出た波形（倍率を掛けたあと）の絶対値の、前に呼んでからの最大を返し、0 に戻す。
        // 音のスレッドが混ぜているあいだに、メインスレッドから呼べる。知らない番号と 0 では 0。
        // 新しい並びは、音のスレッドに遅れて届く。そのため、並びの添字ではなく番号で引く。
        [[nodiscard]] float TakePeak(uint32_t group_id) noexcept;

      private:
        struct GroupRuntime
        {
            uint32_t id = 0;
            int32_t parent = -1;
            LinearRamp gain;
            // このグループへ直に出した声に掛ける倍率（1 か 0）。
            LinearRamp voice_gain;
            // 加工のあるグループの出力に掛ける倍率。一時停止で 0 にする。
            LinearRamp effect_gain;
            // effect_gain が、前の区切りから続いているか。
            bool has_effect_gain = false;
            // この区切りで初めて見たグループか。
            bool is_new = false;
            // effects の中の、このグループの範囲。
            uint32_t first_effect = 0;
            uint32_t effect_count = 0;
        };

        [[nodiscard]] float* GetInput(uint32_t index) noexcept;
        // グループの入れ物の中で、加工と倍率を掛ける。
        void ProcessEffects(GroupRuntime& group, float* input, uint32_t frames) noexcept;
        void RunEffects(const GroupRuntime& group, std::span<float> samples, bool applies_after_gain) noexcept;
        // 並びの添字の最大値を、peak 以上にする。別の番号が入っていたら、0 から始める。
        void RaisePeak(uint32_t index, uint32_t group_id, float peak) noexcept;

        std::array<GroupRuntime, MAX_MIXER_GROUPS> groups{};
        // 前の区切りの値。番号から、倍率の続きを引く。
        std::array<GroupRuntime, MAX_MIXER_GROUPS> previous_groups{};
        uint32_t group_count = 0;
        uint32_t frame_count = 0;
        std::span<const MixerEffectDesc> effects;
        std::span<MixerEffectRunner* const> runners;
        // MAX_MIXER_GROUPS 個の入れ物を、続けて並べたもの。
        std::unique_ptr<float[]> inputs;
        // 並びの添字ごとの、グループの番号（上の 32 ビット）と最大値（下の 32 ビット。float のビット）。
        // 2 つを 1 つの値にして、番号と最大値が食い違わないようにする。ロックは使わない。
        std::array<std::atomic<uint64_t>, MAX_MIXER_GROUPS> peaks{};
        // 最大値を入れてある添字の数。並びが短くなったときに、残りを消すために持つ。
        uint32_t peak_count = 0;
    };
}

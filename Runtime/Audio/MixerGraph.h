#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>

#include "Audio/AudioVoice.h"

namespace SDEngine::Audio
{
    // 大きさを変える長さ（5 ms）。短いと音が割れ、長いと打つ音の出だしが鈍る。
    inline constexpr uint32_t GAIN_RAMP_FRAMES = 240;
    // 混ぜる区切り（10 ms）。少しずつ読む声は、区切りごとに、読み終えた波形が足りるかを調べる。
    inline constexpr uint32_t MIX_SEGMENT_FRAMES = 480;

    // グループごとに声を足し、大きさを掛けて親へ渡す。VoiceMixer が 1 つ持つ。
    // 確保するのは、作るときだけ。ほかの関数は、音のスレッドが呼ぶ。確保、ログ、待ちをしない。
    class MixerGraph
    {
      public:
        MixerGraph();

        // 区切りを始める。使う入れ物を 0 にし、倍率の目標を groups に合わせる。frame_count は MIX_SEGMENT_FRAMES 以下。
        // 初めて見た番号のグループは、すぐに目標の値にする。ほかは、GAIN_RAMP_FRAMES で直線に変える。
        void BeginSegment(std::span<const MixerGroupDesc> groups, uint32_t frame_count) noexcept;

        // 声を足す入れ物の先頭（左右を交互に並べる）。並びに無い番号と 0 では nullptr。BeginSegment のあとに呼ぶ。
        [[nodiscard]] float* FindInput(uint32_t group_id) noexcept;

        // 倍率を掛けて親へ渡し、出力へ足す。output は切らない。長さは frame_count × 2。
        void MixInto(std::span<float> output) noexcept;

        // 音を出さないとき。倍率を、すぐに groups の値にする。最大値は変えない。
        void SnapGains(std::span<const MixerGroupDesc> groups) noexcept;

        // グループを出た波形（倍率を掛けたあと）の絶対値の、前に呼んでからの最大を返し、0 に戻す。
        // 音のスレッドが混ぜているあいだに、メインスレッドから呼べる。知らない番号と 0 では 0。
        // 新しい並びは、音のスレッドに遅れて届く。そのため、並びの添字ではなく番号で引く。
        [[nodiscard]] float TakePeak(uint32_t group_id) noexcept;

      private:
        // 直線に変わる倍率。
        struct Ramp
        {
            float value = 0.0f;
            float target = 0.0f;
            float step = 0.0f;
            uint32_t frames_left = 0;

            void SetTarget(float new_target) noexcept;
            void Snap(float new_target) noexcept;
            // 今の値を返して、1 フレーム進める。
            [[nodiscard]] float Next() noexcept;
        };

        struct GroupRuntime
        {
            uint32_t id = 0;
            int32_t parent = -1;
            Ramp gain;
            // このグループへ直に出した声に掛ける倍率（1 か 0）。
            Ramp voice_gain;
        };

        [[nodiscard]] float* GetInput(uint32_t index) noexcept;
        // 並びの添字の最大値を、peak 以上にする。別の番号が入っていたら、0 から始める。
        void RaisePeak(uint32_t index, uint32_t group_id, float peak) noexcept;

        std::array<GroupRuntime, MAX_MIXER_GROUPS> groups{};
        // 前の区切りの値。番号から、倍率の続きを引く。
        std::array<GroupRuntime, MAX_MIXER_GROUPS> previous_groups{};
        uint32_t group_count = 0;
        uint32_t frame_count = 0;
        // MAX_MIXER_GROUPS 個の入れ物を、続けて並べたもの。
        std::unique_ptr<float[]> inputs;
        // 並びの添字ごとの、グループの番号（上の 32 ビット）と最大値（下の 32 ビット。float のビット）。
        // 2 つを 1 つの値にして、番号と最大値が食い違わないようにする。ロックは使わない。
        std::array<std::atomic<uint64_t>, MAX_MIXER_GROUPS> peaks{};
        // 最大値を入れてある添字の数。並びが短くなったときに、残りを消すために持つ。
        uint32_t peak_count = 0;
    };
}

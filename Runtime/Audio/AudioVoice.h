#pragma once

#include <cstdint>
#include <memory>

namespace SDEngine::Audio
{
    class AudioClipData;

    inline constexpr uint32_t OUTPUT_SAMPLE_RATE = 48000;
    inline constexpr uint32_t OUTPUT_CHANNEL_COUNT = 2;
    // 同時に混ぜる声の上限。超えた分は、音を出さずに位置だけを進める。
    inline constexpr uint32_t MAX_MIXED_VOICES = 32;
    // 管理する声の上限。終わった声も、消すまで数える。
    inline constexpr uint32_t MAX_VOICES = 512;

    // 鳴っている音 1 つを指す値。generation が 0 のものは、どの声も指さない。
    struct VoiceId
    {
        uint32_t index = 0;
        uint32_t generation = 0;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return this->generation != 0;
        }

        [[nodiscard]] bool operator==(const VoiceId&) const noexcept = default;
    };

    struct VoiceParameters
    {
        float volume = 1.0f;
        // 負の値は、逆の順に鳴らす。
        float pitch = 1.0f;
        float left_gain = 1.0f;
        float right_gain = 1.0f;
        // ステレオの左の音を右へ、右の音を左へ出す倍率。モノラルの波形では 0 にする（左右に同じ音が入るため）。
        float left_to_right_gain = 0.0f;
        float right_to_left_gain = 0.0f;
        bool is_looping = false;
        // 小さいほど、声が上限を超えたときに残る。
        int32_t priority = 128;
    };

    struct VoiceDesc
    {
        std::shared_ptr<const AudioClipData> clip;
        VoiceParameters parameters;
        // 0 以上、波形の長さ以下。pitch が負のときに長さを渡すと、終わりから鳴る。
        double start_position_seconds = 0.0;
        bool is_paused = false;
    };

    struct VoiceStatus
    {
        // 終わったあとは 0。
        double position_seconds = 0.0;
        bool is_finished = false;
        // 直前の Update で、混ぜる声に選ばれた。
        bool is_mixed = false;
        // 少しずつ読む音の、読み終えて待っているフレーム数。波形で持つ音では 0。
        uint32_t buffered_frames = 0;
    };
}

#pragma once

#include <array>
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
    // 同時に使うグループの上限。全部の Audio Mixer のグループを合わせた数。
    inline constexpr uint32_t MAX_MIXER_GROUPS = 128;
    // 同時に使う加工の上限。全部の Audio Mixer を合わせた数。
    inline constexpr uint32_t MAX_MIXER_EFFECTS = 64;
    inline constexpr uint32_t MAX_MIXER_EFFECT_PARAMETERS = 14;
    // 混ぜる区切り（10 ms）。少しずつ読む声は、区切りごとに、読み終えた波形が足りるかを調べる。
    inline constexpr uint32_t MIX_SEGMENT_FRAMES = 480;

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
        // 0 なら、グループを通さない。
        uint32_t group_id = 0;
    };

    // 声をまとめて調整するグループ 1 つ。
    struct MixerGroupDesc
    {
        // 0 は使わない。中身を読み直しても、同じグループには同じ番号を使う。
        uint32_t id = 0;
        // 並びの添字。出力へ出すものは -1。親は、いつも子より前に並べる。
        int32_t parent = -1;
        float gain = 1.0f;
        // このグループへ直に出した声を通すか。子の音には効かない。
        bool passes_voices = true;
    };

    enum class MixerEffectType : uint8_t
    {
        LowPass,
        HighPass,
        Echo,
        Reverb,
    };

    // MixerEffectDesc::parameters の添字。Cutoff は Hz。
    enum class FilterParameter : uint8_t
    {
        Cutoff,
        Resonance,
    };

    // MixerEffectDesc::parameters の添字。Delay は ms。ほかは 0〜1 の倍率。
    enum class EchoParameter : uint8_t
    {
        Delay,
        Decay,
        DryMix,
        WetMix,
    };

    // MixerEffectDesc::parameters の添字。名前が Level、Room、Reflections、Reverb のものは mB（100 分の 1 dB）。
    // 時間は秒、Reference は Hz、Diffusion と Density は 0〜100。
    enum class ReverbParameter : uint8_t
    {
        DryLevel,
        Room,
        RoomHighFrequency,
        DecayTime,
        DecayHighFrequencyRatio,
        Reflections,
        ReflectDelay,
        Reverb,
        ReverbDelay,
        Diffusion,
        Density,
        HighFrequencyReference,
        RoomLowFrequency,
        LowFrequencyReference,
    };

    // グループの音を加工するもの 1 つ。
    struct MixerEffectDesc
    {
        // 0 は使わない。同じ加工には、いつも同じ番号を使う。種類を変えるときは、番号も変える。
        uint32_t id = 0;
        // グループの並びの添字。
        uint32_t group = 0;
        MixerEffectType type = MixerEffectType::LowPass;
        // 真なら、グループの gain を掛けたあとの波形に掛ける。
        bool applies_after_gain = false;
        bool is_bypassed = false;
        // 有限の値。範囲の外の値は、鳴らすときに収める。
        std::array<float, MAX_MIXER_EFFECT_PARAMETERS> parameters{};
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

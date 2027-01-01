#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include "Audio/AudioClipData.h"
#include "Audio/AudioDevice.h"
#include "Audio/AudioStream.h"
#include "Audio/AudioVoice.h"
#include "Audio/TripleBuffer.h"
#include "Audio/VoiceMixer.h"
#include "Core/Result.h"

namespace SDEngine::Audio
{
    struct AudioEngineDesc
    {
        // 空なら、装置を開かない。混ぜた波形は、Render で取り出す。
        std::unique_ptr<IAudioDevice> device;
    };

    enum class AudioError : uint8_t
    {
        // 管理する声が MAX_VOICES に達している。
        VoiceLimitExceeded,
    };

    // 声を作り、混ぜて、装置に出す。時間は秒。
    // 少しずつ読む音（AudioClipData::IsStreaming）を鳴らすときは、TaskScheduler が要る。ワーカーで読むため。
    // その音では、pitch の負の値は使えない。警告を 1 回出して、声を終わった扱いにする。
    // 作ったスレッドだけで使う。渡す値の誤り（消した VoiceId、空の clip、有限でない数、負の
    // volume、範囲の外の位置）は、 呼ぶ側のバグとして Check で止める。
    class AudioEngine
    {
      public:
        explicit AudioEngine(AudioEngineDesc desc);
        // 装置を閉じて音のスレッドの終わりを待ってから、波形を捨てる。
        ~AudioEngine();

        AudioEngine(const AudioEngine&) = delete;
        AudioEngine& operator=(const AudioEngine&) = delete;

        // 装置を開き始める。作っただけでは開かない。2 回目からと、装置が空のときは何もしない。
        // 開く処理は数百 ms 掛かることがあるので、別のスレッドで行い、すぐ戻る。
        // 開き終わるまでは、装置が無いときと同じに、Update が位置を進める。
        // 開けなくても落とさず、Update が警告を 1 回出して、開き直す。
        void OpenDevice();
        // 開く処理（開き直しを含む）が、別のスレッドで続いているか。結果は、終わったあとの Update が受け取る。
        [[nodiscard]] bool IsOpeningDevice() const noexcept;

        // 声は、次の Update から鳴る。
        [[nodiscard]] Result<VoiceId, AudioError> CreateVoice(const VoiceDesc& desc);
        // 音は、短い時間で滑らかに消える。
        void DestroyVoice(VoiceId voice);
        void SetVoiceParameters(VoiceId voice, const VoiceParameters& parameters);
        void SetVoicePaused(VoiceId voice, bool is_paused);
        // seconds は 0 以上、波形の長さ以下。前の音は、滑らかに消える。
        void SetVoicePosition(VoiceId voice, double seconds);
        // 終わった声は、DestroyVoice を呼ぶまで終わったまま。上の 3 つを呼んでも、何も起きない。
        [[nodiscard]] VoiceStatus GetVoiceStatus(VoiceId voice) const;
        // 終わった声も数える。
        [[nodiscard]] uint32_t GetVoiceCount() const noexcept;

        // グループの並びを入れ替える。次の Update から使う。声は、VoiceParameters::group_id の番号のグループへ出る。
        // MAX_MIXER_GROUPS を超える数、0 の id、id の重なり、子より後ろの親、有限でないか負の gain は、
        // 呼ぶ側のバグとして Check で止める。
        // effects は、グループの添字の小さい順。同じグループの中では、掛ける順。
        // MAX_MIXER_EFFECTS を超える数、0 の id、id の重なり、グループの外の添字、順の乱れ、有限でない値、
        // 前と違う種類の同じ id は、呼ぶ側のバグとして Check で止める。
        // 初めて見た id の入れ物は、ここで確保する。Echo は 1 つで約 2 MB。
        // 並びから外した加工の残りの音は、捨てる。音のスレッドが使い終える前に同じ id を戻すと、残りは続く。
        void SetMixerGroups(std::span<const MixerGroupDesc> groups, std::span<const MixerEffectDesc> effects = {});
        // 真のあいだ、加工の残りを止めて黙らせる。偽に戻すと、続きから鳴らす。次の Update から使う。
        void SetMixerEffectsPaused(bool is_paused) noexcept;
        // 持っている加工の入れ物の数。音のスレッドが使い終えるのを待っているものも数える。
        [[nodiscard]] uint32_t GetMixerEffectCount() const noexcept;

        // グループを出た波形（倍率を掛けたあと）の絶対値の、前に呼んでからの最大を返し、0 に戻す。1 が 0 dB。
        // group_id は MixerGroupDesc::id。まだ音のスレッドに届いていない番号、知らない番号、0 では 0。
        // 音を出さずに位置を進めたあいだは、値が変わらない。
        [[nodiscard]] float TakeGroupPeak(uint32_t group_id) noexcept;

        // フレームに 1 回呼ぶ。変わった値を、音のスレッドに渡す。
        // 装置を開いていないときと、装置が止まったとみなしているあいだは、elapsed_seconds
        // だけ、音を出さずに位置を進める。
        void Update(double elapsed_seconds);

        // 混ぜた波形を取り出す。装置を渡さずに作ったときだけ使える。Update のあとに呼ぶ。
        void Render(std::span<float> interleaved);

      private:
        static constexpr uint32_t NO_INDEX = UINT32_MAX;

        struct VoiceRecord
        {
            // 消すたびに増やす。古い VoiceId を見分ける。
            uint32_t generation = 1;
            bool is_used = false;
            bool is_paused = false;
            bool is_finished = false;
            bool is_mixed = false;
            // 頼まれた位置を、まだ枠に結び付けていない。
            bool has_requested_position = false;
            double requested_position_seconds = 0.0;
            uint32_t slot = NO_INDEX;
            uint64_t creation_order = 0;
            VoiceParameters parameters;
            std::shared_ptr<const AudioClipData> clip;
        };

        struct SlotRecord
        {
            // 音のスレッドが枠を使い終えるまで、波形を生かしておく。
            std::shared_ptr<const AudioClipData> clip;
            // 少しずつ読む声の入れ物。もう 1 つの持ち主は、読むコルーチン。
            std::shared_ptr<AudioStream> stream;
            std::stop_source stop_source{std::nostopstate};
            uint32_t generation = 0;
            uint32_t voice = NO_INDEX;
        };

        struct EffectRecord
        {
            uint32_t id = 0;
            MixerEffectType type = MixerEffectType::LowPass;
            std::unique_ptr<MixerEffectRunner> runner;
            bool is_listed = false;
            // 並びから外れた。音のスレッドが retired_serial 以上の値を使い終えたら、捨てる。
            bool is_retired = false;
            uint64_t retired_serial = 0;
        };

        [[nodiscard]] VoiceRecord& GetRecord(VoiceId voice);
        [[nodiscard]] const VoiceRecord& GetRecord(VoiceId voice) const;
        void StartOpeningDevice(bool closes_first);
        void FinishOpeningDevice();
        void OnDeviceRender(std::span<float> interleaved) noexcept;
        [[nodiscard]] bool ShouldAdvanceWithoutDevice(double elapsed_seconds, double& advance_seconds);
        void CollectFinishedSlots();
        void CollectRetiredEffects();
        void RefuseReversedStreams();
        void FadeOutSlot(uint32_t slot) noexcept;
        void BindRequestedPositions();
        void ChooseMixedVoices();
        void PublishSlotStates();
        void AdvanceWithoutDevice(double seconds);

        std::unique_ptr<IAudioDevice> device;
        std::vector<VoiceRecord> voices;
        std::vector<uint32_t> free_voices;
        std::vector<SlotRecord> slots;
        std::vector<uint32_t> free_slots;
        // 声を選ぶときの作業用。毎フレーム確保しないように、持ち続ける。
        std::vector<uint32_t> candidates;
        uint32_t voice_count = 0;
        uint64_t next_creation_order = 0;
        bool has_warned_voice_limit = false;
        std::vector<EffectRecord> effects;
        // 音のスレッドが最後に使い終えた MixState::serial。
        std::atomic<uint64_t> mixed_serial = 0;

        // メインスレッドが持つ、枠とグループのいちばん新しい値。Update が、まるごと音のスレッドに渡す。
        std::unique_ptr<MixState> mix_state;
        std::unique_ptr<TripleBuffer<MixState>> published_states;
        std::unique_ptr<VoiceMixer> mixer;
        // 混ぜる処理と published_states の読み手を使うのは、同時に 1
        // つのスレッドだけ。取れたほうが使い、どちらも待たない。
        std::atomic_flag is_mixer_busy;
        // 音のスレッドが混ぜたフレームの数。進まなければ、装置が止まったとみなす。
        std::atomic<uint64_t> device_frame_count = 0;

        bool is_open_requested = false;
        // 開く処理のスレッドを動かしていて、結果をまだ受け取っていない。
        bool is_opening = false;
        // 開いている途中に、装置が混ぜ始めた。二重に進めないよう、メインスレッドは位置を進めない。
        bool has_mixed_while_opening = false;
        // 開く処理のスレッドが、open_result を書いたあとに立てる。
        std::atomic<bool> is_open_finished = false;
        Result<void, std::string> open_result;
        std::jthread open_thread;
        // 装置が開けないか、止まったとみなしている。立っているあいだは、メインスレッドが位置を進める。
        bool is_device_lost = false;
        uint64_t seen_device_frame_count = 0;
        double stalled_seconds = 0.0;
        double seconds_since_open = 0.0;
        // 自分で進めるときの、1 フレームに満たない端数。
        double advance_remainder_frames = 0.0;
    };
}

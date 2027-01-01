#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "Audio/AudioVoice.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Audio/AudioPose.h"
#include "Scene/Entity.h"
#include "Scene/FrameTime.h"

namespace SDEngine::Audio
{
    class AudioClipData;
    class AudioEngine;
}

namespace SDEngine::Scene
{
    class AudioOutput;
    struct AudioClipLookup;
    class Scene;
    struct AudioSource;

    // Audio Source のエンティティと声の対応。Scene が 1 つ持ち、Scene と一緒に捨てる（停止の全体送りで Scene を
    // 入れ替えると、鳴っていた音も止まる）。コピーも移動もしない。
    // AudioEngine を共有して持つので、AudioOutput の持ち主が先に壊れても、声を消せる。
    class AudioScene
    {
      public:
        // owner は、この値を持つ Scene。読むだけの関数が、祖先の有効を調べるために使う。
        explicit AudioScene(Scene& owner);
        // 残っている声を全部消す。
        ~AudioScene();
        AudioScene(const AudioScene&) = delete;
        AudioScene& operator=(const AudioScene&) = delete;

        // 下の関数は、メインスレッドで、システムの Update から呼ぶ。行の状態はその場で変わり、声に渡るのは、
        // 同じフレームの終わり。消したエンティティ、Audio Source の無いエンティティ、無効な Audio Source
        // では、警告を出して何もしない。Play、PlayDelayed、SetTime は、部品の音が空か読めないときも同じ。
        // 止まっているなら、SetTime で書いた位置から鳴らす。鳴っているか待ちなら、初めから鳴らす。
        // 止め置きなら、UnPause と同じ。
        void Play(Entity source);
        // delay_seconds は、Time Scale に関わらない時間。0 以下と有限でない値は、Play と同じ。止め置きなら、
        // UnPause と同じで、秒数は使わない。
        void PlayDelayed(Entity source, float delay_seconds);
        // 本体と重ねた音を、位置を保って止める。待ちの時間は、止め置きのあいだも進む。
        void Pause(Entity source);
        void UnPause(Entity source);
        // 本体と重ねた音を止め、位置を 0 に戻す。
        void Stop(Entity source);
        // 本体の音に重ねて鳴らす。部品の音は見ない。volume は、0 より小さければ 0、有限でなければ 1
        // として扱う。上は限らない。
        void PlayOneShot(Entity source, const AssetRef& clip, float volume = 1.0f);
        // 鳴り終わると消えるエンティティを、フレームの終わりに作る。
        void PlayClipAtPoint(const AssetRef& clip, const Vector3& position, float volume = 1.0f);

        // 本体が待ちか鳴っている、または、重ねた音が鳴っているときに真。止め置きと、全体の一時停止では偽。
        [[nodiscard]] bool IsPlaying(Entity source) const;
        // 本体の音の位置（秒）。重ねた音だけのときは 0。
        [[nodiscard]] float GetTime(Entity source) const;
        // 負、有限でない値、音の長さ以上の値は、警告を出して使わない。止まっているときに書いた値は、次の
        // Play か PlayDelayed の始まりに 1 回だけ使う。
        void SetTime(Entity source, float seconds);

        // 全体の音量。書いた値をそのまま持つ。声へ渡すときだけ、0 より小さい値を 0、有限でない値を 1 にする。
        [[nodiscard]] float GetGlobalVolume() const noexcept;
        void SetGlobalVolume(float volume) noexcept;
        // 全体の一時停止。声と、待ちの時間を止める。
        [[nodiscard]] bool IsGloballyPaused() const noexcept;
        void SetGloballyPaused(bool paused) noexcept;

        // 下の 5 つは AudioSystem だけが呼ぶ。Scene::ForEach の外で呼ぶ。
        // 貯めた PlayClipAtPoint からエンティティを作る。
        void CreateClipEntities(Scene& target);
        // 行を部品に合わせ、待ちを減らし、値を声へ渡す。有効な Audio Source を初めて見たとき、output から
        // AudioEngine を受け取って持つ。待ちは Time Scale を掛ける前の時間、動く速さは掛けたあとの時間で数える。
        void Synchronize(Scene& target, AudioOutput& output, const FrameTime& time);
        // PlayClipAtPoint のエンティティのうち、本体の音が止まったものを消す。
        void DestroyFinishedClipEntities(Scene& target);
        // 全部の声を、位置を保って止める。次の Synchronize で続きから鳴る。
        void HoldVoices();
        // 終わった声を行に写して消す。AudioOutput::Advance のあとに呼ぶ。
        void CollectFinishedVoices();

        // 本体の音の声。HoldVoices や Pause で止めているあいだも返す。行が無い、鳴っていない、読み待ち、
        // 終わったあとは nullopt。
        [[nodiscard]] std::optional<Audio::VoiceId> FindVoice(Entity source) const;

      private:
        enum class RowState : uint8_t
        {
            Stopped,
            // PlayDelayed の時間を待っている。
            Waiting,
            // 声が無いあいだは、音を読み終わるのを待っている。
            Playing,
            Paused,
        };

        // PlayOneShot の音 1 つ。声が無いあいだは、音を読み終わるのを待っている。
        struct Shot
        {
            AssetRef clip;
            float volume = 1.0f;
            uint32_t channel_count = 1;
            uint32_t sample_rate = 1;
            Audio::VoiceId voice;
        };

        struct Row
        {
            // 同じ GUID で作り直したエンティティを、別の行にするための鍵。
            uint32_t pick_id = 0;
            // 初めて見た行は、前が無効だったものとして扱う。再生の始めと、できたエンティティが、同じ道で鳴る。
            bool was_enabled = false;
            // このフレームの有効。行を合わせるときに決め、値を声へ渡すときに使う。
            bool is_enabled = false;
            // PlayClipAtPoint が作ったエンティティ。本体の音が止まったら、エンティティを消す。
            bool destroys_entity = false;
            // 重ねた音を止め置いている。
            bool is_held = false;
            // 止め置きが、待ちの途中で始まった。
            bool has_wait = false;
            // このフレームに PlayDelayed を呼んだ。呼んだフレームの経過時間を、待ちから引かないための印。
            bool is_wait_fresh = false;
            // このフレームに位置を書いた。声の位置は次に進めるまで古いので、start_seconds を読む。
            bool has_seek = false;
            RowState state = RowState::Stopped;
            // 鳴らし始めたときの音。部品の音がこれと違えば、止める。
            AssetRef clip;
            // 鳴らし始めた音のチャンネルの数。ファイルを読み直して音が替わっても、鳴っている声は前の音を
            // 使い続けるので、鳴らし始めたときの値を持つ。1 秒の標本の数と長さも同じ。
            uint32_t channel_count = 1;
            uint32_t sample_rate = 1;
            double length_seconds = 0.0;
            // 声を作るときの位置。止め置きでは、止めた位置。
            float start_seconds = 0.0f;
            // 丸めの誤差で 1 フレーム遅れないように、double で減らす。
            double wait_seconds = 0.0;
            Audio::VoiceId voice;
            // このフレームの、声を出す先のグループ。重ねた音も、同じ値を使う。0 なら、グループを通さない。
            uint32_t group_id = 0;
            // このフレームの、距離と向きの値。重ねた音も、同じ値を使う。
            AudioSpatialState spatial;
            AudioVelocityTracker velocity;
            std::vector<Shot> shots;
        };

        void RefreshRow(Row& row, const AudioSource& source, bool is_enabled);
        void SynchronizeRow(Row& row, Scene& target, Entity entity, bool has_listener, AudioOutput& output,
                            const FrameTime& time);
        void SynchronizeShots(Row& row, const AudioSource& source, bool has_listener);
        void StartVoice(Row& row, const AudioSource& source, std::shared_ptr<const Audio::AudioClipData> clip,
                        bool has_listener);
        // shot が nullptr なら、本体の音の値。
        [[nodiscard]] Audio::VoiceParameters MakeParameters(const AudioSource& source, uint32_t channel_count,
                                                            uint32_t sample_rate, bool has_listener, const Shot* shot,
                                                            const AudioSpatialState& spatial, uint32_t group_id) const;
        void DestroyVoice(Audio::VoiceId& voice);
        void StopBody(Row& row);
        void StopRow(Row& row);
        void BeginBody(Row& row, const AudioSource& source, RowState state, float start_seconds);
        // Play と PlayDelayed の中身。delay_seconds が 0 以下か有限でなければ、待たない。
        void StartBody(Row& row, Entity source, std::string_view function, float delay_seconds);
        void ResumeRow(Row& row);
        // 動かす関数の入口。呼べないときは、警告を出して nullptr を返す。
        [[nodiscard]] Row* PrepareRow(Entity source, std::string_view function);
        // Pause、UnPause、Stop の入口。部品の音が空で、重ねた音も無いときも、警告を出して nullptr を返す。
        [[nodiscard]] Row* PrepareControl(Entity source, std::string_view function);
        // 空の参照と、IAudioClipProvider が無いときは、Failed を返す。
        [[nodiscard]] static AudioClipLookup LookUp(const AssetRef& clip);
        [[nodiscard]] const Row* FindRow(uint32_t pick_id) const;

        struct PendingClip
        {
            AssetRef clip;
            Vector3 position;
            float volume = 1.0f;
        };

        Scene* scene;
        std::shared_ptr<Audio::AudioEngine> engine;
        // 部品を回る順に並べる。毎フレーム、同じ位置の行がそのまま合うので、探さずに済む。
        std::vector<Row> rows;
        std::vector<Guid> walk_stack;
        bool is_holding = false;
        bool has_warned_no_listener = false;
        bool has_warned_many_listeners = false;
        float global_volume = 1.0f;
        // 直前の Synchronize のときの、出力の Mute。
        bool is_output_muted = false;
        // このフレームの Audio Listener。無ければ、既定の姿勢。
        AudioListenerPose listener_pose;
        AudioVelocityTracker listener_velocity;
        // listener_velocity の持ち主。無ければ 0。
        uint32_t listener_pick_id = 0;
        bool is_globally_paused = false;
        // 容量を残して使い回す。
        std::vector<PendingClip> pending_clips;
        // シーンを切り替えても戻さない。残ったエンティティと GUID が重ならないようにする。
        uint64_t next_clip_serial = 0;
    };
}

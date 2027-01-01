#pragma once

#include <cstdint>
#include <vector>

#include "Audio/AudioVoice.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Audio/AudioMixerState.h"
#include "Scene/FrameTime.h"

namespace SDEngine::Audio
{
    class AudioEngine;
}

namespace SDEngine::Scene
{
    // 使っている Audio Mixer の一覧。Audio Source の Output の参照を、声へ渡すグループの番号に替える。
    // AudioOutput が 1 つ持つ。作ったスレッドだけで使う。
    class AudioMixerControl
    {
      public:
        AudioMixerControl();

        // Output の参照から、声へ渡す番号を引く。空なら 0。引けなければ 0 を返し、警告を 1 回出す。
        // 0 の声は、グループを通さずに鳴る。
        [[nodiscard]] uint32_t FindGroupId(const AssetRef& output);
        // 読み直した中身を取り込む。引けなくなったものは、一覧から外す。
        // 声の値を渡す前に、フレームに 1 回呼ぶ。
        void Advance(const FrameTime& time);
        // 今の値を engine へ渡す。
        void Publish(Audio::AudioEngine& engine);
        // 全部の Audio Mixer と、警告の記録を忘れる。次に使うとき、アセットの値から始める。
        void Reset();

      private:
        struct Entry
        {
            Guid guid;
            AudioMixerState state;
        };

        // skipped の中身を除いた、グループの数の合計。
        [[nodiscard]] size_t CountGroups(const Entry* skipped) const noexcept;
        void WarnTooManyGroups(const Guid& guid);
        void WarnMissing(const AssetRef& output);

        std::vector<Entry> mixers;
        // 「引けない」の警告を出した参照。番号が引けたら消す（直したあとに、また壊れたら知らせるため）。
        std::vector<AssetRef> missing_outputs;
        // 「グループが多すぎる」の警告を出した Audio Mixer。取り込めたら消す。
        std::vector<Guid> crowded_mixers;
        // Publish のたびに作り直さないための入れ物。
        std::vector<Audio::MixerGroupDesc> published;
        // Reset でも戻さない。消えかけの声が持つ前の番号と、重ならないようにするため。
        uint32_t next_group_id = 1;
    };
}

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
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

        // 次の 4 つは、スクリプトから呼ぶ。mixer は .mixer の参照。中のグループの参照でもよい。
        // .mixer が引けないとき、グループか加工が多すぎて使えないとき、名前が無いときは、何もせずに偽か空を返す。

        // 音量は dB で、-80〜20 に収める。加工の項目は、ファイルの値と同じ単位で、収めずに持つ（鳴らすときに収まる）。
        // 有限でない値は使わずに偽を返す。同じフレームの GetFloat から読める。
        bool SetFloat(const AssetRef& mixer, std::string_view name, float value);
        // その名前に SetFloat した値。無ければ、最後の Advance で決めた、グループの音量か加工の値。
        [[nodiscard]] std::optional<float> GetFloat(const AssetRef& mixer, std::string_view name);
        // その名前の値を捨てる。音量は、呼んだあとの Advance で変わる。同じフレームの GetFloat は、まだ前の音量を返す。
        bool ClearFloat(const AssetRef& mixer, std::string_view name);
        // seconds を掛けて、Snapshot の値へ移る。呼んだあとの Advance から進む。0 以下なら、その Advance で着く。
        // 移っているあいだに同じ Snapshot を渡すと、残りを新しい時間の速さで進む。
        bool TransitionTo(const AssetRef& mixer, std::string_view snapshot, float seconds);

        // 読み直した中身を取り込み、Snapshot の移りを進める。引けなくなったものは、一覧から外す。
        // 声の値を渡す前に、フレームに 1 回呼ぶ。
        void Advance(const FrameTime& time);
        // 今の値を engine へ渡す。
        void Publish(Audio::AudioEngine& engine);
        // 一覧にある .mixer の、全部のグループの fileID と最大値を、AudioMixerDesc::groups の順で書く。最大値は 0
        // に戻す。 mixer は GUID だけを見る。一覧に無ければ、2 つを空にして偽を返す。一覧には足さない。警告も出さない。
        bool TakePeaks(const AssetRef& mixer, Audio::AudioEngine& engine, std::vector<int64_t>& file_ids,
                       std::vector<float>& peaks) const;
        // 全部の Audio Mixer と、警告の記録を忘れる。次に使うとき、アセットの値から始める。
        void Reset();

      private:
        struct Entry
        {
            Guid guid;
            AudioMixerState state;
        };

        // 一覧に無ければ、引いて足す。引けないときと、グループか加工が多すぎるときは nullptr。
        // 多すぎるときの警告も出す。
        // 返したポインタは、次に一覧が変わるまで使える。
        [[nodiscard]] AudioMixerState* FindOrAdd(const Guid& guid);
        // skipped の中身を除いた、グループの数の合計。
        [[nodiscard]] size_t CountGroups(const Entry* skipped) const noexcept;
        [[nodiscard]] size_t CountEffects(const Entry* skipped) const noexcept;
        // desc を足すと、グループか加工の上限を超えるなら、警告を 1 回出して偽を返す。
        [[nodiscard]] bool CanHold(const Guid& guid, const Asset::AudioMixerDesc& desc, const Entry* skipped);
        void WarnTooManyGroups(const Guid& guid);
        void WarnTooManyEffects(const Guid& guid);
        void WarnMissing(const AssetRef& output);

        std::vector<Entry> mixers;
        // 「引けない」の警告を出した参照。番号が引けたら消す（直したあとに、また壊れたら知らせるため）。
        std::vector<AssetRef> missing_outputs;
        // 「グループが多すぎる」「加工が多すぎる」の警告を出した Audio Mixer。取り込めたら消す。
        std::vector<Guid> crowded_mixers;
        // Publish のたびに作り直さないための入れ物。
        std::vector<Audio::MixerGroupDesc> published;
        std::vector<Audio::MixerEffectDesc> published_effects;
        // Reset でも戻さない。消えかけの声が持つ前の番号と、重ならないようにするため。
        uint32_t next_group_id = 1;
        // Reset でも戻さない。音のスレッドが使い終えていない前の加工と、重ならないようにするため。
        uint32_t next_effect_id = 1;
    };
}

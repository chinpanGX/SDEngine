#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "Asset/AudioMixerFile.h"
#include "Audio/AudioVoice.h"

namespace SDEngine::Scene
{
    // 1 つの Audio Mixer（.mixer）の今の値。音量の単位は dB。アセットの中身は書き換えない。
    class AudioMixerState
    {
      public:
        // desc は nullptr でない。2 回目からは読み直し。同じ fileID のグループは、前の番号のまま。
        // 新しいグループには next_group_id を使い、使うたびに 1 を足す。
        // 読み直しでは、スクリプトの値と Snapshot の移りを、名前と fileID で引き継ぐ。
        void SetDesc(std::shared_ptr<const Asset::AudioMixerDesc> desc, uint32_t& next_group_id);
        // ポインタが替わったかを比べるため。
        [[nodiscard]] const std::shared_ptr<const Asset::AudioMixerDesc>& GetDesc() const noexcept;
        // グループの fileID から番号を引く。今の中身に無ければ 0。
        [[nodiscard]] uint32_t FindGroupId(int64_t file_id) const noexcept;

        // 次の 4 つは、名前が無ければ、何もせずに偽か空を返す。value は、範囲の中の有限の値。
        bool SetFloat(std::string_view name, float value) noexcept;
        [[nodiscard]] std::optional<float> GetFloat(std::string_view name) const noexcept;
        bool ClearFloat(std::string_view name) noexcept;
        // seconds は有限の値。
        bool TransitionTo(std::string_view snapshot, float seconds) noexcept;
        // Snapshot の移りを進めて、鳴らす音量を決める。フレームに 1 回呼ぶ。
        void Advance(float delta_seconds) noexcept;

        // 全部のグループを、desc と同じ並びで groups の後ろに足す。parent は、groups の中の添字に直す。
        void AppendGroups(std::vector<Audio::MixerGroupDesc>& groups) const;

      private:
        void ApplyMuteAndSolo();
        [[nodiscard]] std::optional<size_t> FindParameter(std::string_view name) const noexcept;
        // スクリプトの値を見ない、Snapshot だけで決まる音量。
        [[nodiscard]] float SnapshotVolume(size_t group) const noexcept;
        void UpdateVolumes() noexcept;

        std::shared_ptr<const Asset::AudioMixerDesc> desc;
        // desc の groups と同じ並び。parent は、この並びの中の添字。
        std::vector<Audio::MixerGroupDesc> groups;
        // グループごとの、最後の Advance で決めた音量。
        std::vector<float> volumes;
        // グループごとの、移り始めの音量。
        std::vector<float> from;
        // SetFloat の値。desc の exposed_parameters と同じ並び。
        std::vector<std::optional<float>> parameter_values;
        // 移った先の Snapshot の添字。
        size_t target_snapshot = 0;
        // 移りの進んだ割合（0〜1）。
        float fraction = 1.0f;
        // 移る時間（秒）。
        float duration = 0.0f;
    };
}

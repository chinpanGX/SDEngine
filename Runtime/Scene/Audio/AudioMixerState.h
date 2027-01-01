#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Asset/AudioMixerFile.h"
#include "Audio/AudioVoice.h"

namespace SDEngine::Scene
{
    // 1 つの Audio Mixer（.mixer）の今の値。
    class AudioMixerState
    {
      public:
        // desc は nullptr でない。2 回目からは読み直し。同じ fileID のグループは、前の番号のまま。
        // 新しいグループには next_group_id を使い、使うたびに 1 を足す。
        void SetDesc(std::shared_ptr<const Asset::AudioMixerDesc> desc, uint32_t& next_group_id);
        // ポインタが替わったかを比べるため。
        [[nodiscard]] const std::shared_ptr<const Asset::AudioMixerDesc>& GetDesc() const noexcept;
        // グループの fileID から番号を引く。今の中身に無ければ 0。
        [[nodiscard]] uint32_t FindGroupId(int64_t file_id) const noexcept;
        // 全部のグループを、desc と同じ並びで groups の後ろに足す。parent は、groups の中の添字に直す。
        void AppendGroups(std::vector<Audio::MixerGroupDesc>& groups) const;

      private:
        void ApplyMuteAndSolo();

        std::shared_ptr<const Asset::AudioMixerDesc> desc;
        // desc の groups と同じ並び。parent は、この並びの中の添字。
        std::vector<Audio::MixerGroupDesc> groups;
    };
}

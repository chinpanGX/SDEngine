#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    // グループの音量の範囲（dB）。外の値は、読むときに収める。
    inline constexpr float MIN_MIXER_VOLUME = -80.0f;
    inline constexpr float MAX_MIXER_VOLUME = 20.0f;

    struct AudioMixerGroupDesc
    {
        int64_t file_id = 0;
        std::string name;
        // groups の添字。Master は -1。親は、いつも子より前に並ぶ。
        int32_t parent = -1;
        bool is_muted = false;
        bool is_solo = false;
        // 値を持つだけで、音は変わらない。
        bool is_bypassed = false;

        bool operator==(const AudioMixerGroupDesc&) const = default;
    };

    struct AudioMixerSnapshotDesc
    {
        int64_t file_id = 0;
        std::string name;
        // groups と同じ並びの音量（dB）。-80〜20 に収めてある。
        std::vector<float> volumes;

        bool operator==(const AudioMixerSnapshotDesc&) const = default;
    };

    // スクリプトから名前で変えられる、グループの音量。
    struct AudioMixerExposedParameterDesc
    {
        std::string name;
        // groups の添字。
        int32_t group = 0;

        bool operator==(const AudioMixerExposedParameterDesc&) const = default;
    };

    // Audio Mixer（.mixer）の中身。
    struct AudioMixerDesc
    {
        // 0 番は Master。Master から、子の並びの順に、深さを先に回った順。
        std::vector<AudioMixerGroupDesc> groups;
        // 1 つ以上。
        std::vector<AudioMixerSnapshotDesc> snapshots;
        // snapshots の添字。鳴り始めに使う Snapshot。
        int32_t start_snapshot = 0;
        std::vector<AudioMixerExposedParameterDesc> exposed_parameters;

        bool operator==(const AudioMixerDesc&) const = default;
    };

    struct AudioMixerFile
    {
        AudioMixerDesc desc;
        // Console に出す文。使えない所を直して読んだときに、直した所ごとに 1 件。
        std::vector<std::string> warnings;
    };

    struct AudioMixerError
    {
        std::string message;
        // 読めなかったドキュメントの区切りの行（1 から）。ファイルの行に結び付かないときは 0。
        uint32_t line = 0;
    };

    // Audio Mixer の YAML を読む。形は Unity の .mixer と同じ。無い項目と空の項目は既定の値。
    // YAML の形が違うときと、値が読めないときは AudioMixerError。形は合っているが使えない所（無い子、2 つの親を持つ子、
    // 輪になる子、無い Snapshot を指す初めの Snapshot、同じ名前の音量）は、外すか直して warnings に入れる。
    // エラーにする決まりは、エディタの AudioMixerSerializer と同じにする（違うと、エディタで開けるのに
    // 動かないファイルができるため）。
    [[nodiscard]] Result<AudioMixerFile, AudioMixerError> LoadAudioMixer(std::string_view yaml);

    [[nodiscard]] Result<AudioMixerFile, AudioMixerError> LoadAudioMixerFile(const std::filesystem::path& path);
}

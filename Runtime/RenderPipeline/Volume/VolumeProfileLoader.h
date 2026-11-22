#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "Core/Result.h"
#include "RenderPipeline/Volume/VolumeProfile.h"

namespace SDEngine::RenderPipeline
{
    struct VolumeProfileError
    {
        // 1 始まり。ファイルの行に結び付かないとき（ファイルが開けない、など）は 0。
        uint32_t line = 0;
        std::string message;
    };

    // `.volumeprofile` の YAML（D-ENG-59。形は 13_Volume §3.1）から VolumeProfile
    // を作る。エディタが書いたファイルを読むだけで、 ランタイムは書かない（D-EDT-03）。components
    // の並びの順にコンポーネントを持つ。
    // 登録されていない型（エディタだけが持つ型や、新しい版の型）とパラメータは、読まずに飛ばす。
    // ファイルの形の誤り、登録された型の serializedVersion の食い違い、値の誤りは VolumeProfileError。
    // rapidyaml の例外は、この関数の中で捕まえて Result に変える（D-ENG-14）。
    // 接続中は、エディタから届いた同じ YAML の文字列から作る（SyncDoc。FR-EDT-14 でつなぐ）。
    [[nodiscard]] Result<VolumeProfile, VolumeProfileError> ParseVolumeProfile(std::string_view yaml);

    // ファイルを読んで ParseVolumeProfile する。
    [[nodiscard]] Result<VolumeProfile, VolumeProfileError> LoadVolumeProfile(const std::filesystem::path& path);
}

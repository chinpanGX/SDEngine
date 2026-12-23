#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "Core/Result.h"
#include "Runtime/CommandLine.h"

// CommandLine*.cpp の中だけで使う。
namespace SDEngine
{
    // 引数 1 つずつの解析が書き込む先。
    struct ParseState
    {
        CommandLineOptions options;
        // 既定と同じ 1 を渡したときも、組み合わせの検査で見分けるために持つ。
        bool has_variant_repeat = false;
    };

    // 値が無いときの扱い。
    enum class ValueRule : uint8_t
    {
        // 「<引数> に値が無い」の誤りにする。
        Required,
        // 引数の並びの終わりなら、空の値で apply を呼ぶ（--debug-widget）。
        EmptyAtEnd,
        // 終わりか、次が -- で始まるなら、空の値で apply を呼ぶ（--editor-overlay）。
        EmptyBeforeOption,
    };

    struct ValueArgument
    {
        std::string_view name;
        Result<void, std::string> (*apply)(ParseState& state, std::string_view value);
        ValueRule rule = ValueRule::Required;
    };

    // パスを入れるだけの引数の apply。
    template <std::optional<std::filesystem::path> CommandLineOptions::* Member>
    Result<void, std::string> StorePath(ParseState& state, std::string_view value)
    {
        state.options.*Member = std::filesystem::path(value);
        return {};
    }

    // 表に無い名前なら nullptr。
    [[nodiscard]] const ValueArgument* FindSceneArgument(std::string_view name);
    [[nodiscard]] const ValueArgument* FindRenderSettingArgument(std::string_view name);
    [[nodiscard]] const ValueArgument* FindProcessArgument(std::string_view name);

    // フレーム数と scene_file を決めて書き込むので、const にしない。
    [[nodiscard]] Result<void, std::string> CheckCombinations(ParseState& state);
}

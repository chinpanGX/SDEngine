#pragma once

#include <filesystem>
#include <span>
#include <string>

#include <cstddef>

namespace SDEngine::Tests
{
    // テストの exe から上に向かって SDEngine.slnx を探した、リポジトリの直下。見つからなければバグとして止める。
    [[nodiscard]] std::filesystem::path FindRepositoryRoot();

    // 改行などを変えずに、ファイルの全体を読む。読めなければ空の文字列を返す（比べるテストは、空と違うことで失敗する）。
    [[nodiscard]] std::string ReadAllBytes(const std::filesystem::path& path);

    // 呼ぶたびに別の、空の一時フォルダを作る。
    [[nodiscard]] std::filesystem::path MakeTemporaryDirectory();

    // 文字列の中身を、ハッシュに渡すバイト列として見る。
    [[nodiscard]] std::span<const std::byte> AsBytes(const std::string& text);

    // Build/bin/<構成>/Runtime.exe。テストの exe（Build/tests/<構成>/）と同じ構成のものを探す。
    [[nodiscard]] std::filesystem::path RuntimeExePath();
}

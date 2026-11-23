#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace SDEngine
{
    enum class LogLevel : uint8_t
    {
        Info,
        Warning,
        Error,
    };

    // ログの 1 件。エディタへ送る LogBatch の 1 件（21_通信と同期 3.4 節）と同じ項目を持つ。
    struct LogEntry
    {
        LogLevel level = LogLevel::Info;
        // 書いた時刻（UNIX 時刻のミリ秒）。
        int64_t time = 0;
        std::string category = "General";
        std::string message;
        // 任意。元のファイルと行。無いときは空と 0。
        std::string file;
        int32_t line = 0;
        // 任意。シェーダのエラーなど、アセットに結びつくときのアセットのパス。無いときは空。
        std::string asset;
    };

    // 登録した受け手を識別する値。RemoveLogSink に渡す。
    using LogSinkHandle = uint64_t;
    using LogSink = std::function<void(const LogEntry&)>;

    // 行ごとに書き出す。RunTests.bat が Build/test-log.txt に残すので、落ちても途中までは残るようにするため。
    // カテゴリを渡さない関数は "General" にする。
    void LogInfo(std::string_view message);
    void LogInfo(std::string_view category, std::string_view message);
    void LogWarning(std::string_view message);
    void LogWarning(std::string_view category, std::string_view message);
    void LogError(std::string_view message);
    void LogError(std::string_view category, std::string_view message);

    // 項目をすべて指定して書く（time が 0 のときは今の時刻を入れる）。カテゴリ付きの関数もここを通る。
    void WriteLog(LogEntry entry);

    // 書いたログを、標準出力とデバッガの出力に加えて、登録した受け手にも渡す。
    // 受け手は、どのスレッドからも呼ばれる。中で例外を投げてはいけない。
    // 受け手の中でログを書いても、その分は受け手には渡さない（ロックが二重にかからず、再帰もしない）。
    // 受け手の中から AddLogSink / RemoveLogSink を呼んではいけない。
    // RemoveLogSink は、実行中の受け手の呼び出しが終わるまで待つので、戻ったあとは受け手が呼ばれない。
    [[nodiscard]] LogSinkHandle AddLogSink(LogSink sink);
    void RemoveLogSink(LogSinkHandle handle);
}

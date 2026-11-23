#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include "Core/Log.h"

namespace SDEngine::EditorLink
{
    // TakeBatch が返す、送る分のログ。
    struct LogForwardBatch
    {
        // 古いものから順。最大 LogForwarder::MAX_ENTRIES 件。
        std::vector<LogEntry> entries;
        // たまっているあいだに、あふれて捨てた件数。0 でなければ「N 件省略」の 1 件を足して送る。
        uint32_t dropped_count = 0;
    };

    // ログの受け手（AddLogSink）から受けたログをためて、10 Hz まで、1 回に 256 件までの束にして渡す
    // （21_通信と同期 3.4 節）。Push はどのスレッドからも呼べる。TakeBatch はメインスレッドだけが呼ぶ。
    // 時刻は引数で受け取り、テストで進められる。
    class LogForwarder
    {
      public:
        using Clock = std::chrono::steady_clock;

        static constexpr uint32_t MAX_ENTRIES = 256;
        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        LogForwarder();

        // ログを 1 件ためる。MAX_ENTRIES 件を超えたら、古いものを捨てて数える。例外を投げない。
        void Push(const LogEntry& entry) noexcept;

        // HelloAck を受けた。これ以降の TakeBatch が、ためた分を渡す。
        void MarkConnected();

        // つながっていて、前回の渡しから MIN_INTERVAL 以上たっている（最初の 1 回は必ず）ときに、
        // たまった分を渡す。それ以外、ためた分が無いときは、空の束を返す（確保しない）。
        LogForwardBatch TakeBatch(Clock::time_point now);

      private:
        std::mutex mutex;
        // 環状の並び。古い順に start から count 件。
        std::vector<LogEntry> ring;
        uint32_t start = 0;
        uint32_t count = 0;
        uint32_t dropped = 0;
        bool connected = false;
        std::optional<Clock::time_point> last_taken;
    };
}

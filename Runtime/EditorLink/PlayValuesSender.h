#pragma once

#include <chrono>
#include <functional>
#include <optional>

#include "Core/Guid.h"
#include "EditorLink/Protocol/Envelope.h"

namespace SDEngine::EditorLink
{
    // 再生中に時刻（Time Of Day の time）が変わったとき、PlayValues を 10 Hz まで送る（FR-TOD-02、D-PH-31）。
    // メインループから、再生中のフレームごとに Update を呼ぶ。停止中は Reset を呼ぶ（次の再生の最初の値を送るため）。
    // 時刻は引数で受け取り、テストで進められる。メッセージを作る確保は、送るときだけ（再生中でエディタとつながっているとき）。
    class PlayValuesSender
    {
      public:
        using Clock = std::chrono::steady_clock;

        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        using SendFunction = std::function<void(const Envelope&)>;

        explicit PlayValuesSender(SendFunction send);

        // 前回の送信から MIN_INTERVAL 以上たち（最初の 1 回は必ず）、値が前回送った値と違うときだけ送る。送ったら
        // true。
        bool Update(Clock::time_point now, const Guid& entity, float time);

        // 送った値を忘れる。
        void Reset();

      private:
        SendFunction send;
        std::optional<Clock::time_point> last_sent;
        std::optional<float> last_value;
    };
}

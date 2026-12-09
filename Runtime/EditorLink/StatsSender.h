#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>

namespace SDEngine::EditorLink
{
    // 1 回の送信の元になる値（Stats メッセージと同じ中身）。gpu_ms は、測っていないとき負の値。
    struct StatsSample
    {
        float fps = 0.0f;
        float cpu_ms = 0.0f;
        float gpu_ms = -1.0f;
        bool debug_layer_enabled = false;
        int32_t debug_layer_error_count = 0;
        int32_t debug_layer_warning_count = 0;
    };

    // Stats の JSON（エンベロープごと。MakeEnvelope(Stats) と同じ中身）を buffer に書き、書いた分を返す。
    // 確保しない。nan と無限大は 0 にする。buffer に入らないときは空の文字列を返す。
    [[nodiscard]] std::string_view FormatStatsJson(const StatsSample& sample, std::span<char> buffer);

    // Stats を 10 Hz まで送る。メインループから毎フレーム Update を呼ぶ。
    // 時刻は引数で受け取り、テストで進められる。Update は確保しない（文字列は固定の大きさのバッファに書く）。
    class StatsSender
    {
      public:
        using Clock = std::chrono::steady_clock;

        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        // 文字列を送る先（EditorSession::SendJson など）。
        using SendFunction = std::function<void(std::string_view json)>;

        explicit StatsSender(SendFunction send);

        // 前回の送信から MIN_INTERVAL 以上たっている（最初の 1 回は必ず）ときだけ送る。送ったら true。
        bool Update(Clock::time_point now, const StatsSample& sample);

      private:
        SendFunction send;
        std::optional<Clock::time_point> last_sent;
        std::array<char, 256> buffer{};
    };
}

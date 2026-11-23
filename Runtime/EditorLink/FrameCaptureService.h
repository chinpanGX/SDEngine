#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    // CaptureFrame の問い合わせ（FR-EDT-09。D-EDT-16）を受けて、次のフレームの絵を PNG に書く段取りをする。
    // 絵の取り出し（GPU の読み戻しと PNG の書き出し）は、メインループが行い、結果をここに返す（Complete、Fail）。
    // ここは GPU も画像も知らないので、接続が無くてもテストできる。メインスレッドだけで使う。
    class FrameCaptureService
    {
      public:
        // エンベロープを送る先（EditorSession::Send など）。
        using SendFunction = std::function<void(const Envelope&)>;

        // Scene View の接続（FR-SV-01）まで、ビューはランタイムの窓 1 つだけ。
        static constexpr int32_t MAIN_VIEW_ID = 0;

        explicit FrameCaptureService(SendFunction send);

        // CaptureFrame の問い合わせなら処理して true。ほかのメッセージは何もせず false。
        // 本文が読めない、ビューが違う、前の依頼がまだ終わっていないときは、すぐ written = false で答える。
        bool HandleMessage(const Envelope& envelope);

        // 次のフレームで書く依頼があるか。
        [[nodiscard]] bool HasPending() const noexcept;

        // 依頼の中身。HasPending が真のときだけ呼ぶ。
        [[nodiscard]] const CaptureFrame& GetPending() const;

        // 依頼どおり書けた（width と height は書いた絵の大きさ）。依頼は終わる。
        void Complete(uint32_t width, uint32_t height);

        // 書けなかった。理由を返して、依頼は終わる。
        void Fail(std::string_view error);

      private:
        void Reply(const CaptureFrameResult& result);

        SendFunction send;
        std::optional<CaptureFrame> pending;
        std::optional<int64_t> pending_corr;
    };
}

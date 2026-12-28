#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <span>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "EditorLink/Protocol/Envelope.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine::EditorLink
{
    // 1 つだけ選んだ UI の、並べる部品が決めた値と親の大きさを UiDrivenRect で送る。Inspector は、保存した値の
    // 代わりにこの値を出す。メインループから、UiLayoutSystem が済んだあとに、フレームごとに Update を呼ぶ。
    // 停止中も呼ぶ（停止中も配置を計算するため）。メッセージを作る確保は、送るときだけ。
    class UiDrivenRectSender
    {
      public:
        using Clock = std::chrono::steady_clock;

        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        using SendFunction = std::function<void(const Envelope&)>;

        explicit UiDrivenRectSender(SendFunction send);

        // 送ったら true。次のときは送らない。
        // - 選択が 1 つでない（Inspector が欄を出さない）。
        // - 選んだものに配置が無い。自分の値も、祖先の大きさも、部品が決めていない。
        // - 前に送ったものと、エンティティも値も同じ。
        // - 前に送ったものと同じエンティティで、前の送信から MIN_INTERVAL たっていない。
        //   あけているあいだに変わった値は、MIN_INTERVAL たったあとの呼び出しで送る。
        // 違うエンティティを選んだときは、あけずに送る（選び直した Inspector に、すぐ値を出すため）。
        bool Update(Clock::time_point now, Scene::Scene& scene, std::span<const Guid> selection);

      private:
        SendFunction send;
        std::optional<Clock::time_point> last_sent;
        Guid last_entity;
        Vector2 last_anchored_position;
        Vector2 last_size_delta;
        Vector2 last_parent_size;
    };
}

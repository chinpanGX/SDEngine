#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "Core/Result.h"

struct HWND__;
struct IDataObject;

namespace SDEngine::EditorLink
{
    // 子ウィンドウに登録する OLE のドロップ先（3.4 節の方式 A）。Project からドロップされたアセットの GUID と、
    // 子ウィンドウの画素の座標を handler に渡す。登録も解除も、ウィンドウを作ったスレッド（OleInitialize 済み）で行う。
    class ViewDropTarget
    {
      public:
        // guid は 32 桁の小文字（ハイフンなし）。x と y は、子ウィンドウの画素の座標。
        using DropHandler = std::function<void(std::string_view guid, int32_t x, int32_t y)>;

        [[nodiscard]] static Result<std::unique_ptr<ViewDropTarget>> Register(HWND__* window, DropHandler handler);

        // データの形式（SDEngine.AssetGuid、Unicode のテキスト、テキスト）のどれかから、アセットの GUID を取り出す。
        // ハイフンと波括弧は取り除き、小文字にそろえる。GUID でなければ nullopt。
        [[nodiscard]] static std::optional<std::string> ExtractGuid(IDataObject& data);

        ~ViewDropTarget();
        ViewDropTarget(const ViewDropTarget&) = delete;
        ViewDropTarget& operator=(const ViewDropTarget&) = delete;

        // OLE が呼ぶ Drop と同じ処理。screen_x と screen_y は画面の座標。テストが OLE の操作なしで呼ぶ。
        void Drop(IDataObject& data, int32_t screen_x, int32_t screen_y);

      private:
        struct Target;

        explicit ViewDropTarget(HWND__* window);

        HWND__* window = nullptr;
        Target* target = nullptr;
    };
}

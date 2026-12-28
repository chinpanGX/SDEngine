#pragma once

#include <optional>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/Text.h"

namespace SDEngine::Scene
{
    // UiLayoutSystem が、Text と Image の望ましい大きさを引く入口。Scene は Asset の読み込みに依存できないため、
    // 実体は呼び出し側（Runtime.exe の UiContentLibrary、テスト）が作ってここに置く。
    // 触るのは、システムを動かすスレッド（メインスレッド）だけ。
    class IUiContentProvider
    {
      public:
        virtual ~IUiContentProvider() = default;

        // 折り返さないときの幅。UI の単位。
        [[nodiscard]] virtual float GetTextWidth(const Guid& entity, const Text& text) = 0;
        // width で折り返したときの高さ。UI の単位。
        [[nodiscard]] virtual float GetTextHeight(const Guid& entity, const Text& text, float width) = 0;
        // 画像の px。空の参照と読めない画像は空。
        [[nodiscard]] virtual std::optional<Vector2> GetImageSize(const AssetRef& sprite) = 0;
    };

    // nullptr なら、Text と Image の望ましい大きさは 0。呼び出し側が所有し、外す前に nullptr を入れる。
    void SetUiContentProvider(IUiContentProvider* provider) noexcept;
    [[nodiscard]] IUiContentProvider* GetUiContentProvider() noexcept;
}

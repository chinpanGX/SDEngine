#pragma once

#include <span>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 裏で読むシーンが使うモデルとテクスチャを、エンティティを作る前に読む入口。
    // Scene は描画のライブラリを参照できないので、実体はランタイムが持つ。どの関数も、メインスレッドで呼ぶ。
    class ISceneAssetPreloader
    {
      public:
        virtual ~ISceneAssetPreloader() = default;
        virtual void Begin(std::span<const AssetRef> references) = 0;
        // 1 で、読み込みと転送が済んだ。
        [[nodiscard]] virtual float GetProgress() const = 0;
        // 済んだ物を、描画が引く表に渡す。途中の物は捨てる。
        virtual void Commit() = 0;
        // 全部捨てる。
        virtual void Cancel() = 0;
    };
}

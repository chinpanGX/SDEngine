#pragma once

#include <vector>

#include <DirectXMath.h>

#include "Core/Guid.h"

namespace SDEngine::Scene
{
    class Scene;

    // 親から順にワールド行列（LocalToWorld）を計算する。根から深さ優先で、Children の順に回る。
    // 走査用のスタックはメンバに持って使い回し、定常状態ではヒープを確保しない（D-ENG-37）。
    class TransformSystem
    {
      public:
        void Update(Scene& scene);

      private:
        struct Node
        {
            Guid guid;
            DirectX::XMFLOAT4X4 parent_world;
        };

        std::vector<Node> stack;
    };

    // スレッドごとの TransformSystem で Update する。システムの自己登録（FR-ECS-03）ができるまでの入口。
    void UpdateTransforms(Scene& scene);
}

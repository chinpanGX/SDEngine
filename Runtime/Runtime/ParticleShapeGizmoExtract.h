#pragma once

#include <memory>
#include <span>
#include <vector>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"

namespace SDEngine::Scene
{
    class Scene;
    struct ParticleSystem;
}

namespace SDEngine
{
    // 形の線。線分の両端を 2 点ずつ、エンティティから見た位置で足す。Shape がオフなら足さない。
    // Cone の線は長さ 5 まで。Sphere と Hemisphere の円は、Arc によらず 1 周を描く。
    void AppendParticleShapeLines(const Scene::ParticleSystem& system, std::vector<Float3>& points);

    // 選んだ Particle System の出る形の線を集める。点の配列を使い回し、定常の状態ではヒープを確保しない。
    class ParticleShapeGizmoExtract
    {
      public:
        // out は空にしてから足す。集めるのは、エンティティが親を含めてアクティブで、部品と Shape が有効なものだけ。
        // 子はたどらない。位置が有限でないか、遠すぎて描く計算があふれる部品は、全部の線を足さない。
        // out の点は、次に呼ぶまで使える。
        void Extract(Scene::Scene& scene, std::span<const Guid> selection,
                     std::vector<RenderPipeline::ColliderGizmoInput>& out);

      private:
        std::vector<std::shared_ptr<std::vector<Float3>>> buffers;
    };
}

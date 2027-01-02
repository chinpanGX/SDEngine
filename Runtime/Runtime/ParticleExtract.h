#pragma once

#include "RenderPipeline/RenderScene.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine
{
    class ModelLibrary;

    // 再生している粒を、世界の座標にして、out.particles と out.particle_batches の終わりに足す。
    // 足すのは、エンティティが親を含めてアクティブで、Particle System と Particle System Renderer が有効で、
    // 材質を選んであり、粒が 1 つ以上ある部品だけ。粒の状態（ParticleScene）が無ければ、何もしない。
    // Render Mode が Mesh の部品は、models でメッシュを引けたものだけを足す。models が nullptr なら足さない。
    // out の容量は残すので、定常の状態ではヒープを確保しない。
    void ExtractParticles(Scene::Scene& scene, RenderPipeline::RenderScene& out, ModelLibrary* models = nullptr);
}

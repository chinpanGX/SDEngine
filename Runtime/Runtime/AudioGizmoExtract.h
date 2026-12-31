#pragma once

#include <span>
#include <vector>

#include "Core/Guid.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine
{
    // selection のエンティティが持つ Audio Source の、Min Distance と Max Distance の球を、この順に集める。
    // out は空にしてから足す。容量は残すので、定常の状態ではヒープを確保しない。
    // 集めるのは、エンティティが親を含めてアクティブで、Audio Source が有効で、Spatial Blend が 0 でないものだけ。
    // 子はたどらない。球の中心は、音の計算と同じ位置。半径に、エンティティの拡大は掛けない。
    // 半径が 0 の球、位置が有限でない Audio Source の球、遠すぎて描く計算があふれる球は足さない。
    void ExtractAudioRanges(Scene::Scene& scene, std::span<const Guid> selection,
                            std::vector<RenderPipeline::ColliderGizmoInput>& out);

    // 有効で、親を含めてアクティブな Audio Source と Audio Listener のアイコンを、render_scene.audio_icons に集める。
    // 列は空にしてから足す。並びは、Audio Source が先、Audio Listener があと。位置が有限でないものは足さない。
    // アイコンは 1 つのエンティティに 1 つだけにする。render_scene の lights、cameras、volumes に同じ番号がある
    // エンティティと、Audio Source を足したエンティティの Audio Listener は飛ばす。
    // このため、lights、cameras、volumes を埋めたあとに呼ぶ。
    void ExtractAudioIcons(Scene::Scene& scene, RenderPipeline::RenderScene& render_scene);
}

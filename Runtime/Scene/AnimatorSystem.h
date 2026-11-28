#pragma once

#include <cstdint>

#include "Scene/System.h"

namespace SDEngine::Scene
{
    class Scene;
    struct Animator;
    struct AnimatorPlaybackState;

    enum class ClipSwitchResult : uint8_t
    {
        // 前の更新と同じクリップ（初めの再生も含む）。
        Unchanged,
        // 別のクリップに替わった。再生位置を 0 に戻した。
        Switched,
        // 番号が範囲の外、Clips が空、要素が空の参照。state は変えない。
        Invalid,
    };

    // Current Clip を、前の更新で再生した番号（state.played_clip）と比べる（FR-ANIM-04）。
    // 替わっていたら再生位置を 0 に戻す（ブレンドしない。D-ANIM-04）。
    // ブレンドを足すときは、この結果に混ぜる時間を足す。
    [[nodiscard]] ClipSwitchResult ResolveClipSwitch(const Animator& animator, AnimatorPlaybackState& state);

    // Animator のクリップを、ボーン（子孫の VrmNodeReference を持つエンティティ）の Transform に書く（FR-ANIM-02）。
    // Simulation の段階で、TransformSystem より前に動く。再生中だけ動き、停止中はボーンが最後の姿勢のまま残る。
    // 再生位置は delta × speed ずつ進む。VRM とクリップは IAnimationProvider で引く（無ければ何もしない）。
    // 結び付けは最初のフレームとクリップが変わったときだけ（そのときはヒープを確保する）。定常状態では確保しない。
    class AnimatorSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };

    // 有効な全 Animator を、再生位置 time_seconds の姿勢にする（再生中かどうかによらない。--animation-time 用）。
    void ApplyAnimatorPoses(Scene& scene, double time_seconds);
}

#pragma once

#include <cstdint>
#include <optional>

namespace SDEngine::Scene
{
    // Scroll Rect と Scrollbar の計算。軸ごとに使う。Unity 6000.6.10f1（uGUI 2.6.0）を動かして測った値と合うのは、
    // 次のもの。RubberDelta、SmoothDamp（Mathf.SmoothDamp）、ComputeHandleAnchors、中身が枠以上のときの
    // ComputeScrollbarSize。CalculateScrollOverflow は、枠より小さい中身を寄せる端が、中身の Pivot が左上のときだけ
    // 測った値と合う。この関数だけでは、いつも左と上へ寄せる。呼び出し側が、中身の範囲を Pivot を中心に枠の大きさまで
    // 広げてから渡すので、画面では Unity と同じく Pivot の側へ寄る。
    // ComputeScrollbarDragValue は測っていない。つまみの中心を押した所に合わせる、ここでの設計。

    // 端の超え。範囲を動かして枠に合わせるための移動量で、合っていれば 0。axis は 0 が X、1 が Y。
    [[nodiscard]] float CalculateScrollOverflow(float content_min, float content_size, float view_min, float view_size,
                                                int32_t axis) noexcept;
    // 端を超えてドラッグしたときに、実際に見せる超え。引くほど重くなり、枠の大きさには届かない。
    [[nodiscard]] float RubberDelta(float overflow, float view_size) noexcept;
    // current を target へなめらかに近づけた値。velocity は、次の呼び出しに渡す。target は超えない。
    [[nodiscard]] float SmoothDamp(float current, float target, float& velocity, float smooth_time,
                                   float delta) noexcept;

    // つまみの、棒の軸のアンカー。
    struct HandleAnchors
    {
        float min = 0.0f;
        float max = 1.0f;
    };

    // 0〜1 に切る。有限でなければ fallback。
    [[nodiscard]] float ClampScrollRatio(float value, float fallback) noexcept;
    // value と size は 0〜1 に切って使う。有限でない value は 0、size は 1 とみなす。
    [[nodiscard]] HandleAnchors ComputeHandleAnchors(float value, float size, bool is_reversed) noexcept;
    // 枠と中身の大きさの比で決まる、つまみの長さの割合。端を超えた分だけ短くする。求まらなければ 1。
    [[nodiscard]] float ComputeScrollbarSize(float content_size, float view_size, float overflow) noexcept;
    // つまみの中心が cursor に来る value。cursor は容器の局所座標で、つまみをつかんだ所のずれを引いておく。
    // handle_size は、つまみの長さから軸の Size Delta を引いた値。
    // つまみの動ける長さが 0 以下か、結果が有限でなければ空。
    [[nodiscard]] std::optional<float> ComputeScrollbarDragValue(float cursor, float container_min,
                                                                 float container_size, float handle_size, float size,
                                                                 bool is_reversed) noexcept;
}

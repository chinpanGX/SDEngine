#include "pch.h"
#include "Scene/UI/LayoutGroupMath.h"

#include <algorithm>
#include <cmath>

#include "Core/Assert.h"

namespace SDEngine::Scene
{
    namespace
    {
        float Finite(float value) noexcept
        {
            return std::isfinite(value) ? value : 0.0f;
        }

        // 子が求める大きさ。合計と割り当てで同じ値を使うために、ここだけで決める。
        // 大きさを決めない Group では、子の今の大きさが、縮まない大きさになる。Force Expand は、伸びる重みを 1
        // 以上にする。
        UiAxisSizes Measure(const UiAxisRule& rule, const UiAxisChild& child) noexcept
        {
            UiAxisSizes demand;
            if (rule.control_size)
            {
                demand.min = Finite(child.sizes.min);
                demand.preferred = std::max(Finite(child.sizes.preferred), demand.min);
                demand.flexible = std::max(Finite(child.sizes.flexible), 0.0f);
            }
            else
            {
                demand.min = Finite(child.fixed_size);
                demand.preferred = demand.min;
            }
            if (rule.force_expand)
            {
                demand.flexible = std::max(demand.flexible, 1.0f);
            }
            return demand;
        }

        // 割り当てた区画（slot）に子を置く。大きさを決めない Group では、子の大きさを変えずに、区画の中で揃える。
        UiAxisPlacement PutInSlot(const UiAxisRule& rule, const UiAxisChild& child, float slot_offset,
                                  float slot_size) noexcept
        {
            if (rule.control_size)
            {
                return {.offset = Finite(slot_offset), .size = Finite(slot_size)};
            }
            const float own_size = Finite(child.fixed_size);
            return {.offset = Finite(slot_offset + (slot_size - own_size) * rule.alignment), .size = own_size};
        }

        // 並べる向きの配り方。親が Preferred の合計より小さいときは、Min と Preferred のあいだを同じ割合で配る。
        // 大きいときは、余りを Flexible の重みで配る。伸びる子が無ければ、余りは揃えに使う。
        struct MainAxisShare
        {
            // Min から Preferred へ、どこまで広げるか（0〜1）。
            float preferred_fill = 0.0f;
            // Flexible の 1 あたりの長さ。
            float per_flexible = 0.0f;
            // 最初の子の位置。
            float first_offset = 0.0f;
        };

        MainAxisShare ShareMainAxis(const UiAxisRule& rule, const UiAxisSizes& total, float parent_size) noexcept
        {
            MainAxisShare share;
            share.first_offset = Finite(rule.padding_begin);
            const float spare = parent_size - total.preferred;
            if (spare > 0.0f && total.flexible > 0.0f)
            {
                share.per_flexible = spare / total.flexible;
            }
            else if (spare > 0.0f)
            {
                share.first_offset += spare * rule.alignment;
            }
            const float growable = total.preferred - total.min;
            if (growable > 0.0f)
            {
                const float fill = (parent_size - total.min) / growable;
                // NaN は 1 にしない。比べる順を、下、上の順に決めておく。
                share.preferred_fill = fill < 0.0f ? 0.0f : (fill > 1.0f ? 1.0f : fill);
            }
            return share;
        }

        // 並べる向きと反対の向きの、区画の大きさ。Padding の内側いっぱいを、子の Min と上限のあいだに切る。
        // 上限は、伸びる子は親の大きさ、伸びない子は Preferred。
        float FitCrossSlot(const UiAxisSizes& demand, float parent_size, float inner_size) noexcept
        {
            const float upper = demand.flexible > 0.0f ? parent_size : demand.preferred;
            // 下限を先に比べる。Min が上限より大きいときは、Min のままはみ出す。
            // std::clamp は、下限が上限より大きいと未定義の動作になるので使わない。
            if (inner_size < demand.min)
            {
                return demand.min;
            }
            return inner_size > upper ? upper : inner_size;
        }
    }

    float GetAlignment(LayoutChildAlignment alignment, int32_t axis) noexcept
    {
        const uint32_t index = static_cast<uint32_t>(alignment);
        // 範囲の外の番号は、右と下に寄せる（ファイルの壊れた値で、外にはみ出させないため）。
        const uint32_t step = axis == 0 ? index % 3 : std::min<uint32_t>(index / 3, 2);
        return static_cast<float>(step) * 0.5f;
    }

    UiAxisSizes SumLinearAxis(const UiAxisRule& rule, std::span<const UiAxisChild> children) noexcept
    {
        UiAxisSizes total;
        for (const UiAxisChild& child : children)
        {
            const UiAxisSizes demand = Measure(rule, child);
            if (rule.is_main_axis)
            {
                total.min += demand.min;
                total.preferred += demand.preferred;
                total.flexible += demand.flexible;
            }
            else
            {
                total.min = std::max(total.min, demand.min);
                total.preferred = std::max(total.preferred, demand.preferred);
                total.flexible = std::max(total.flexible, demand.flexible);
            }
        }
        if (rule.is_main_axis && children.size() > 1)
        {
            // 間隔は、子のあいだにだけ入る。
            const float gaps = Finite(rule.spacing) * static_cast<float>(children.size() - 1);
            total.min += gaps;
            total.preferred += gaps;
        }
        const float padding = Finite(rule.padding_begin) + Finite(rule.padding_end);
        total.min = Finite(total.min + padding);
        total.preferred = std::max(Finite(total.preferred + padding), total.min);
        total.flexible = Finite(total.flexible);
        return total;
    }

    void PlaceLinearAxis(const UiAxisRule& rule, const UiAxisSizes& total, float size,
                         std::span<const UiAxisChild> children, std::span<UiAxisPlacement> placements) noexcept
    {
        Check(children.size() == placements.size(), "子と置き場所の数が合わない");
        const float parent_size = Finite(size);
        const float padding_begin = Finite(rule.padding_begin);
        const float padding = padding_begin + Finite(rule.padding_end);

        if (!rule.is_main_axis)
        {
            // 子は重ならないので、1 つずつ、Padding の内側で揃える。
            const float inner_size = parent_size - padding;
            for (size_t i = 0; i < children.size(); ++i)
            {
                const float slot_size = FitCrossSlot(Measure(rule, children[i]), parent_size, inner_size);
                const float slot_offset = padding_begin + (parent_size - slot_size - padding) * rule.alignment;
                placements[i] = PutInSlot(rule, children[i], slot_offset, slot_size);
            }
            return;
        }

        const MainAxisShare share = ShareMainAxis(rule, total, parent_size);
        const float spacing = Finite(rule.spacing);
        float cursor = share.first_offset;
        for (size_t i = 0; i < children.size(); ++i)
        {
            const UiAxisSizes demand = Measure(rule, children[i]);
            const float slot_size = Finite(demand.min + (demand.preferred - demand.min) * share.preferred_fill +
                                           demand.flexible * share.per_flexible);
            placements[i] = PutInSlot(rule, children[i], cursor, slot_size);
            cursor += slot_size + spacing;
        }
    }
}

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

        // 合計と割り当てで同じ値を使うために、子の値をここだけで決める。
        UiAxisSizes ResolveChild(const UiAxisRule& rule, const UiAxisChild& child) noexcept
        {
            UiAxisSizes sizes;
            if (rule.control_size)
            {
                sizes.min = Finite(child.sizes.min);
                sizes.preferred = std::max(Finite(child.sizes.preferred), sizes.min);
                sizes.flexible = std::max(Finite(child.sizes.flexible), 0.0f);
            }
            else
            {
                sizes.min = Finite(child.fixed_size);
                sizes.preferred = sizes.min;
            }
            if (rule.force_expand)
            {
                sizes.flexible = std::max(sizes.flexible, 1.0f);
            }
            return sizes;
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
        const float padding = Finite(rule.padding_begin) + Finite(rule.padding_end);
        UiAxisSizes total;
        for (const UiAxisChild& child : children)
        {
            const UiAxisSizes sizes = ResolveChild(rule, child);
            if (rule.is_main_axis)
            {
                total.min += sizes.min;
                total.preferred += sizes.preferred;
                total.flexible += sizes.flexible;
            }
            else
            {
                total.min = std::max(total.min, sizes.min);
                total.preferred = std::max(total.preferred, sizes.preferred);
                total.flexible = std::max(total.flexible, sizes.flexible);
            }
        }
        if (rule.is_main_axis && children.size() > 1)
        {
            const float gaps = Finite(rule.spacing) * static_cast<float>(children.size() - 1);
            total.min += gaps;
            total.preferred += gaps;
        }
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
        const float begin = Finite(rule.padding_begin);
        const float padding = begin + Finite(rule.padding_end);
        const float spacing = Finite(rule.spacing);
        const float alignment = rule.alignment;

        if (!rule.is_main_axis)
        {
            const float inner = parent_size - padding;
            for (size_t i = 0; i < children.size(); ++i)
            {
                const UiAxisSizes sizes = ResolveChild(rule, children[i]);
                const float upper = sizes.flexible > 0.0f ? parent_size : sizes.preferred;
                // 下限を先に比べる。Min が親より大きいときは、Min のままはみ出す（Unity の Mathf.Clamp と同じ順）。
                // std::clamp は、下限が上限より大きいと未定義の動作になるので使わない。
                const float cell = inner < sizes.min ? sizes.min : (inner > upper ? upper : inner);
                const float start = begin + (parent_size - cell - padding) * alignment;
                const float fixed = Finite(children[i].fixed_size);
                placements[i] = rule.control_size ? UiAxisPlacement{Finite(start), Finite(cell)}
                                                  : UiAxisPlacement{Finite(start + (cell - fixed) * alignment), fixed};
            }
            return;
        }

        float position = begin;
        float flexible_scale = 0.0f;
        const float spare = parent_size - total.preferred;
        if (spare > 0.0f)
        {
            if (total.flexible > 0.0f)
            {
                flexible_scale = spare / total.flexible;
            }
            else
            {
                // 伸びる子が無いときだけ、余りを揃えに使う。
                position = begin + spare * alignment;
            }
        }
        float preferred_ratio = 0.0f;
        if (total.preferred > total.min)
        {
            const float ratio = (parent_size - total.min) / (total.preferred - total.min);
            preferred_ratio = ratio < 0.0f ? 0.0f : (ratio > 1.0f ? 1.0f : ratio);
        }
        for (size_t i = 0; i < children.size(); ++i)
        {
            const UiAxisSizes sizes = ResolveChild(rule, children[i]);
            const float cell =
                Finite(sizes.min + (sizes.preferred - sizes.min) * preferred_ratio + sizes.flexible * flexible_scale);
            const float fixed = Finite(children[i].fixed_size);
            placements[i] = rule.control_size ? UiAxisPlacement{Finite(position), cell}
                                              : UiAxisPlacement{Finite(position + (cell - fixed) * alignment), fixed};
            position += cell + spacing;
        }
    }
}

#include "pch.h"
#include "Scene/UI/UiLayoutStages.h"

#include <algorithm>
#include <cmath>

#include "Scene/UI/GridLayoutMath.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiContentProvider.h"
#include "Scene/UI/UiLayoutMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        float Finite(float value) noexcept
        {
            return std::isfinite(value) ? value : 0.0f;
        }

        UiAxisRule MakeRule(const UiLayoutNode& node, int32_t axis) noexcept
        {
            const LinearLayoutGroupSettings& group = node.group;
            const bool is_x = axis == 0;
            return UiAxisRule{
                .padding_begin = static_cast<float>(is_x ? group.padding_left : group.padding_top),
                .padding_end = static_cast<float>(is_x ? group.padding_right : group.padding_bottom),
                .spacing = group.spacing,
                .alignment = GetAlignment(group.child_alignment, axis),
                .control_size = is_x ? group.child_control_width : group.child_control_height,
                .force_expand = is_x ? group.child_force_expand_width : group.child_force_expand_height,
                .is_main_axis = (node.is_group_vertical ? 1 : 0) == axis,
            };
        }

        // 望ましい大きさの候補をまとめる。負の値は「無し」。
        struct SizeCandidate
        {
            float min = -1.0f;
            float preferred = -1.0f;
            float flexible = -1.0f;

            void Merge(float other_min, float other_preferred, float other_flexible) noexcept
            {
                this->min = std::max(this->min, Finite(other_min));
                this->preferred = std::max(this->preferred, Finite(other_preferred));
                this->flexible = std::max(this->flexible, Finite(other_flexible));
            }
        };

        Vector2 GetImagePreferredSize(const Image& image, IUiContentProvider* provider)
        {
            if (provider == nullptr)
            {
                return {};
            }
            const std::optional<Vector2> size = provider->GetImageSize(image.sprite);
            if (!size.has_value())
            {
                return {};
            }
            // Sliced は、角を潰さずに描ける最小の大きさにする（Unity の Image と同じ）。
            return image.type == ImageType::Sliced
                       ? Vector2{image.border_left + image.border_right, image.border_bottom + image.border_top}
                       : *size;
        }

        // Layout Element の値が 0 以上なら、ほかの部品の値より優先する。
        void Override(float& target, float value) noexcept
        {
            if (value >= 0.0f)
            {
                target = Finite(value);
            }
        }

        UiAxisSizes ComputeOwnSizes(const UiLayoutNode& node, int32_t axis)
        {
            IUiContentProvider* provider = GetUiContentProvider();
            const Entity entity = node.entity;
            SizeCandidate candidate;
            if (entity.Has<Text>() && entity.Read<Text>().enabled)
            {
                float preferred = 0.0f;
                if (provider != nullptr)
                {
                    const Text& text = entity.Read<Text>();
                    preferred = axis == 0 ? provider->GetTextWidth(entity.GetGuid(), text)
                                          : provider->GetTextHeight(entity.GetGuid(), text, node.rect.size.x);
                }
                candidate.Merge(0.0f, preferred, -1.0f);
            }
            if (entity.Has<Image>() && entity.Read<Image>().enabled)
            {
                candidate.Merge(0.0f, AxisOf(GetImagePreferredSize(entity.Read<Image>(), provider), axis), -1.0f);
            }
            if (node.has_group)
            {
                const UiAxisSizes& total = node.group_totals[static_cast<size_t>(axis)];
                candidate.Merge(total.min, total.preferred, total.flexible);
            }
            if (node.has_element && node.element.enabled)
            {
                const LayoutElement& element = node.element;
                Override(candidate.min, axis == 0 ? element.min_width : element.min_height);
                Override(candidate.preferred, axis == 0 ? element.preferred_width : element.preferred_height);
                Override(candidate.flexible, axis == 0 ? element.flexible_width : element.flexible_height);
            }
            UiAxisSizes sizes;
            sizes.min = std::max(candidate.min, 0.0f);
            sizes.preferred = std::max(candidate.preferred, sizes.min);
            sizes.flexible = std::max(candidate.flexible, 0.0f);
            return sizes;
        }

        bool IsFitted(const UiLayoutNode& node, int32_t axis) noexcept
        {
            return node.fit[static_cast<size_t>(axis)] != ContentFitMode::Unconstrained;
        }

        float GetFittedSize(const UiLayoutNode& node, int32_t axis) noexcept
        {
            const size_t slot = static_cast<size_t>(axis);
            return node.fit[slot] == ContentFitMode::MinSize ? node.sizes[slot].min : node.sizes[slot].preferred;
        }

        // 並べる子を scratch に集める。再帰を使わず、subtree_end で次の兄弟へ進む。
        void CollectLayoutChildren(std::span<const UiLayoutNode> nodes, uint32_t parent, int32_t axis,
                                   UiLayoutScratch& scratch)
        {
            scratch.indices.clear();
            scratch.children.clear();
            for (uint32_t child = parent + 1; child < nodes[parent].subtree_end; child = nodes[child].subtree_end)
            {
                const UiLayoutNode& node = nodes[child];
                if (!node.is_layout_child)
                {
                    continue;
                }
                scratch.indices.push_back(child);
                // 親が大きさを決めない子は、合わせたあとの大きさで並べる。1 回の計算で、入れ子の一覧まで決まる。
                const float fixed_size =
                    IsFitted(node, axis) ? GetFittedSize(node, axis) : AxisOf(node.value.size_delta, axis);
                scratch.children.push_back(UiAxisChild{node.sizes[static_cast<size_t>(axis)], fixed_size});
            }
        }

        UiAxisSizes SumGridAxis(const UiLayoutNode& node, uint32_t child_count, int32_t axis) noexcept
        {
            UiAxisSizes total = axis == 0 ? SumGridWidth(node.grid, child_count)
                                          : SumGridHeight(node.grid, child_count, node.rect.size.x);
            // Unity は、負の合計を 0 として使う。
            total.min = std::max(total.min, 0.0f);
            total.preferred = std::max(total.preferred, 0.0f);
            return total;
        }

        // 1 つの軸で、親の四角とアンカーから、自分の四角と位置を決める。
        void PlaceByAnchors(UiLayoutNode& node, const UiRect& parent_rect, int32_t axis) noexcept
        {
            if (node.has_rect)
            {
                // X と Y は別々に決まるので、もう一方の軸がまだ決まっていなくても、この軸の値は正しい。
                const UiRectPlacement placement = ComputeUiRect(parent_rect, node.value);
                AxisOf(node.rect.min, axis) = AxisOf(placement.rect.min, axis);
                AxisOf(node.rect.size, axis) = AxisOf(placement.rect.size, axis);
                AxisOf(node.position, axis) = AxisOf(placement.position, axis);
            }
            else
            {
                // Rect Transform の無い途中のエンティティは、大きさ 0 の四角として、Transform をそのまま使う。
                AxisOf(node.position, axis) =
                    axis == 0 ? node.transform.local_position.x : node.transform.local_position.y;
            }
        }

        // 1 つの軸で、親の左上から数えた置き場所を、子の四角と位置に直す。
        void PlaceChild(UiLayoutNode& node, const UiRect& parent_rect, int32_t axis,
                        const UiAxisPlacement& placement) noexcept
        {
            const float parent_min = AxisOf(parent_rect.min, axis);
            const float parent_size = AxisOf(parent_rect.size, axis);
            const float pivot = AxisOf(node.value.pivot, axis);
            // Y は上向きが正なので、上の端から引く。
            AxisOf(node.position, axis) =
                axis == 0 ? parent_min + placement.offset + placement.size * pivot
                          : parent_min + parent_size - placement.offset - placement.size * (1.0f - pivot);
            AxisOf(node.rect.size, axis) = placement.size;
            AxisOf(node.rect.min, axis) = -pivot * placement.size;
        }

        // indices は、grid の並べる子。
        void PlaceGridChildren(std::span<UiLayoutNode> nodes, const UiLayoutNode& parent, int32_t axis,
                               std::span<const uint32_t> indices) noexcept
        {
            const Vector2 cell_size{Finite(parent.grid.cell_size.x), Finite(parent.grid.cell_size.y)};
            if (axis == 0)
            {
                // 列の数は親の高さでも変わるので、ここでは幅だけを決める。X の位置は、Y の段で入れ直す。
                for (const uint32_t index : indices)
                {
                    PlaceChild(nodes[index], parent.rect, 0, {0.0f, cell_size.x});
                }
                return;
            }
            const GridCells cells =
                ComputeGridCells(parent.grid, static_cast<uint32_t>(indices.size()), parent.rect.size);
            for (uint32_t i = 0; i < cells.child_count; ++i)
            {
                const Vector2 offset = GetGridCellOffset(parent.grid, cells, i);
                PlaceChild(nodes[indices[i]], parent.rect, 0, {offset.x, cell_size.x});
                PlaceChild(nodes[indices[i]], parent.rect, 1, {offset.y, cell_size.y});
            }
        }
    }

    void UiLayoutScratch::Reserve(uint32_t count)
    {
        this->indices.reserve(count);
        this->children.reserve(count);
        this->placements.reserve(count);
    }

    void AggregateAxis(std::span<UiLayoutNode> nodes, UiNodeRange range, int32_t axis, UiLayoutScratch& scratch)
    {
        const size_t slot = static_cast<size_t>(axis);
        // 後ろから回ると、子が親より先に済む。
        for (uint32_t index = range.end; index-- > range.begin;)
        {
            UiLayoutNode& node = nodes[index];
            if (node.has_group)
            {
                CollectLayoutChildren(nodes, index, axis, scratch);
                node.group_totals[slot] = node.is_group_grid
                                              ? SumGridAxis(node, static_cast<uint32_t>(scratch.indices.size()), axis)
                                              : SumLinearAxis(MakeRule(node, axis), scratch.children);
            }
            // Text を測るのは重いので、親の Control Child Size か、自分の Content Size Fitter が使う軸だけにする。
            if (IsFitted(node, axis) || (node.is_layout_child && MakeRule(nodes[node.parent], axis).control_size))
            {
                node.sizes[slot] = ComputeOwnSizes(node, axis);
            }
        }
    }

    void AssignAxis(std::span<UiLayoutNode> nodes, UiNodeRange range, int32_t axis, UiLayoutScratch& scratch)
    {
        // 根の Canvas は、呼ぶ側が入れた四角を使う。
        if (range.begin < range.end && nodes[range.begin].parent != range.begin)
        {
            PlaceByAnchors(nodes[range.begin], nodes[nodes[range.begin].parent].rect, axis);
        }
        const UiDrivenFlags position_flag = axis == 0 ? UiDrivenFlags::PositionX : UiDrivenFlags::PositionY;
        const UiDrivenFlags size_flag = axis == 0 ? UiDrivenFlags::Width : UiDrivenFlags::Height;
        // 前から回ると、親の大きさが子より先に決まる。
        for (uint32_t index = range.begin; index < range.end; ++index)
        {
            UiLayoutNode& parent = nodes[index];
            if (IsFitted(parent, axis))
            {
                parent.driven |= size_flag;
                // 位置は、親が先に決めている。大きさだけを変えるので、Pivot は動かない。
                const float size = GetFittedSize(parent, axis);
                AxisOf(parent.rect.size, axis) = size;
                AxisOf(parent.rect.min, axis) = -AxisOf(parent.value.pivot, axis) * size;
            }
            for (uint32_t child = index + 1; child < parent.subtree_end; child = nodes[child].subtree_end)
            {
                PlaceByAnchors(nodes[child], parent.rect, axis);
            }
            if (!parent.has_group)
            {
                continue;
            }

            CollectLayoutChildren(nodes, index, axis, scratch);
            // Grid は、どちらの軸も Cell Size にする。縦と横は、Control Child Size が真の軸だけ、大きさを決める。
            const bool is_size_driven = parent.is_group_grid || MakeRule(parent, axis).control_size;
            for (const uint32_t child : scratch.indices)
            {
                nodes[child].driven |= is_size_driven ? position_flag | size_flag : position_flag;
            }
            if (parent.is_group_grid)
            {
                PlaceGridChildren(nodes, parent, axis, scratch.indices);
                continue;
            }
            scratch.placements.resize(scratch.children.size());
            PlaceLinearAxis(MakeRule(parent, axis), parent.group_totals[static_cast<size_t>(axis)],
                            AxisOf(parent.rect.size, axis), scratch.children, scratch.placements);
            for (size_t i = 0; i < scratch.indices.size(); ++i)
            {
                PlaceChild(nodes[scratch.indices[i]], parent.rect, axis, scratch.placements[i]);
            }
        }
    }
}

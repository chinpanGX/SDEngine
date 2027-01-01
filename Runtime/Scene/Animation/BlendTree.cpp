#include "pch.h"
#include "Scene/Animation/BlendTree.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace SDEngine::Scene
{
    namespace
    {
        // これから葉か節にする子。clip が空なら木。
        struct PendingChild
        {
            const Asset::BlendTreeChildDesc* desc = nullptr;
            std::optional<BlendTree::Clip> clip;
            // 子の並びの中の位置。外の木では空。
            std::optional<uint32_t> slot;
            int32_t tree = -1;
        };

        void Compute1DWeights(std::span<const float> thresholds, float parameter, std::span<float> weights)
        {
            const float value = std::isnan(parameter) ? thresholds.front()
                                                      : std::clamp(parameter, thresholds.front(), thresholds.back());
            // 同じしきい値が並ぶと、間の幅が 0 になる。割り算の前に、等しいものを全部 1 にして終える。
            bool has_equal = false;
            for (size_t i = 0; i < thresholds.size(); ++i)
            {
                if (thresholds[i] == value)
                {
                    weights[i] = 1.0f;
                    has_equal = true;
                }
            }
            if (has_equal)
            {
                return;
            }
            for (size_t i = 0; i + 1 < thresholds.size(); ++i)
            {
                if (thresholds[i] < value && value < thresholds[i + 1])
                {
                    const double low = thresholds[i];
                    const double ratio = (value - low) / (thresholds[i + 1] - low);
                    weights[i] = static_cast<float>(1.0 - ratio);
                    weights[i + 1] = static_cast<float>(ratio);
                    return;
                }
            }
        }
    }

    void ComputeBlendTreeWeights(const BlendTreeInput& input, std::span<float> weights)
    {
        std::ranges::fill(weights, 0.0f);
        // 2D の木は、読み込みが使えない木にするので、ここには来ない。
        if (input.type == Asset::BlendTreeType::Simple1D && !input.thresholds.empty())
        {
            Compute1DWeights(input.thresholds, input.value.x, weights);
        }
    }

    void BlendTree::Build(std::span<const Asset::BlendTreeDesc> trees, int32_t root,
                          const std::function<std::optional<Clip>(const AssetRef&)>& find_clip)
    {
        *this = {};
        std::vector<PendingChild> stack;
        if (root >= 0)
        {
            stack.push_back({.tree = root});
        }
        std::vector<PendingChild> used;
        while (!stack.empty())
        {
            const PendingChild item = stack.back();
            stack.pop_back();
            if (item.slot)
            {
                this->children[*item.slot] = {
                    .is_leaf = item.clip.has_value(),
                    .index = static_cast<uint32_t>(item.clip ? this->leaves.size() : this->nodes.size())};
            }
            if (item.clip)
            {
                const float length = item.clip->length;
                this->leaves.push_back({.motion = item.clip->motion,
                                        .length = std::isfinite(length) && length > 0.0f ? length : 1.0f,
                                        .speed = item.desc->speed});
                continue;
            }

            const Asset::BlendTreeDesc& tree = trees[static_cast<size_t>(item.tree)];
            used.clear();
            if (tree.parameter_x >= 0)
            {
                for (const Asset::BlendTreeChildDesc& child : tree.children)
                {
                    PendingChild pending{.desc = &child, .tree = child.blend_tree};
                    if (child.blend_tree < 0 && !(child.motion == AssetRef{}))
                    {
                        pending.clip = find_clip(child.motion);
                    }
                    if (child.blend_tree >= 0 || pending.clip)
                    {
                        used.push_back(pending);
                    }
                }
            }
            if (tree.type == Asset::BlendTreeType::Simple1D)
            {
                std::ranges::stable_sort(used, {}, [](const PendingChild& child) { return child.desc->threshold; });
            }
            this->nodes.push_back({.type = tree.type,
                                   .parameter_x = tree.parameter_x,
                                   .parameter_y = tree.parameter_y,
                                   .first_child = static_cast<uint32_t>(this->children.size()),
                                   .child_count = static_cast<uint32_t>(used.size())});
            for (PendingChild& child : used)
            {
                child.slot = static_cast<uint32_t>(this->children.size());
                this->children.emplace_back();
                this->thresholds.push_back(child.desc->threshold);
                this->positions.push_back(child.desc->position);
            }
            // 後ろから積むと、先頭の子から取り出せる。
            stack.insert(stack.end(), used.rbegin(), used.rend());
        }
        this->weights.assign(this->children.size(), 0.0f);
    }

    void BlendTree::Evaluate(std::span<const AnimatorParameterValue> parameters)
    {
        const auto read = [parameters](int32_t index) {
            return index < 0 ? 0.0f : parameters[static_cast<size_t>(index)].float_value;
        };
        if (!this->nodes.empty())
        {
            this->nodes.front().weight = 1.0f;
        }
        // 親が先に並ぶので、節の重みは、読むときには決まっている。
        for (const Node& node : this->nodes)
        {
            const std::span<float> node_weights = std::span(this->weights).subspan(node.first_child, node.child_count);
            ComputeBlendTreeWeights(
                {.type = node.type,
                 .thresholds = std::span(this->thresholds).subspan(node.first_child, node.child_count),
                 .positions = std::span(this->positions).subspan(node.first_child, node.child_count),
                 .value = {read(node.parameter_x), read(node.parameter_y)}},
                node_weights);
            for (uint32_t i = 0; i < node.child_count; ++i)
            {
                const Child& child = this->children[node.first_child + i];
                const float weight = node.weight * node_weights[i];
                if (child.is_leaf)
                {
                    this->leaves[child.index].weight = weight;
                }
                else
                {
                    this->nodes[child.index].weight = weight;
                }
            }
        }

        double weight_sum = 0.0;
        double length_sum = 0.0;
        for (const Leaf& leaf : this->leaves)
        {
            weight_sum += leaf.weight;
            length_sum += static_cast<double>(leaf.weight) * leaf.length / std::abs(static_cast<double>(leaf.speed));
        }
        // 和が 1 より小さいのは、子の無い木に重みがあるとき。その木には長さが無いので、葉だけで割り直す。
        // 和が 1 を超えるとき（同じしきい値）は、Unity と同じく割らない。
        this->cycle_length = weight_sum <= 0.0  ? 1.0f
                             : weight_sum < 1.0 ? static_cast<float>(length_sum / weight_sum)
                                                : static_cast<float>(length_sum);
    }

    std::span<const BlendTree::Leaf> BlendTree::GetLeaves() const noexcept
    {
        return this->leaves;
    }

    float BlendTree::GetCycleLength() const noexcept
    {
        return this->cycle_length;
    }
}

#include "pch.h"
#include "Scene/Animation/BlendTree.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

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

        // float の最大値を 2 乗しても、あふれないように double で計算する。
        struct Double2
        {
            double x = 0.0;
            double y = 0.0;
        };

        Double2 ToDouble(const Float2& value)
        {
            return {value.x, value.y};
        }

        Double2 Subtract(const Double2& a, const Double2& b)
        {
            return {a.x - b.x, a.y - b.y};
        }

        double Dot(const Double2& a, const Double2& b)
        {
            return a.x * b.x + a.y * b.y;
        }

        double Cross(const Double2& a, const Double2& b)
        {
            return a.x * b.y - a.y * b.x;
        }

        double Length(const Double2& value)
        {
            return std::sqrt(Dot(value, value));
        }

        // a から b への角。反時計回りが正。
        double Angle(const Double2& a, const Double2& b)
        {
            return std::atan2(Cross(a, b), Dot(a, b));
        }

        // 自分を原点に置き、相手が line にあるときの重み。自分の上で 1、相手の上で 0。同じ位置の相手では下げない。
        double Falloff(const Double2& value, const Double2& line)
        {
            const double length_squared = Dot(line, line);
            return length_squared > 0.0 ? 1.0 - Dot(value, line) / length_squared : 1.0;
        }

        void FillEqually(std::span<float> weights)
        {
            std::ranges::fill(weights, static_cast<float>(1.0 / static_cast<double>(weights.size())));
        }

        void Normalize(std::span<float> weights)
        {
            double sum = 0.0;
            for (const float weight : weights)
            {
                sum += weight;
            }
            if (sum <= 0.0 || !std::isfinite(sum))
            {
                FillEqually(weights);
                return;
            }
            for (float& weight : weights)
            {
                weight = static_cast<float>(weight / sum);
            }
        }

        void ComputeSimpleDirectionalWeights(std::span<const Float2> positions, const Float2& parameter,
                                             std::span<float> weights)
        {
            const Float2 value = std::isfinite(parameter.x) && std::isfinite(parameter.y) ? parameter : Float2{};
            if (const auto same = std::ranges::find(positions, value); same != positions.end())
            {
                weights[static_cast<size_t>(same - positions.begin())] = 1.0f;
                return;
            }
            const auto center = std::ranges::find(positions, Float2{});
            const auto give_rest = [&](double rest) {
                if (center != positions.end())
                {
                    weights[static_cast<size_t>(center - positions.begin())] += static_cast<float>(rest);
                    return;
                }
                for (float& weight : weights)
                {
                    weight += static_cast<float>(rest / static_cast<double>(weights.size()));
                }
            };
            if (value == Float2{})
            {
                give_rest(1.0);
                return;
            }

            constexpr double TURN = 2.0 * std::numbers::pi;
            // ちょうど 180 度を、計算の誤差で 180 度より小さいと見ないための幅。
            constexpr double HALF_TURN_LIMIT = std::numbers::pi - 1e-6;
            const Double2 p = ToDouble(value);
            // 値をはさむ 2 つの子。left は反時計回り、right は時計回りで一番近い。
            size_t left = 0;
            size_t right = 0;
            double left_angle = std::numeric_limits<double>::infinity();
            double right_angle = std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < positions.size(); ++i)
            {
                if (positions[i] == Float2{})
                {
                    continue;
                }
                double angle = Angle(p, ToDouble(positions[i]));
                if (angle < 0.0)
                {
                    angle += TURN;
                }
                if (angle < left_angle)
                {
                    left = i;
                    left_angle = angle;
                }
                // 値と同じ向きの子は 0 に直さない。left の側だけで数えると、Unity の重みと合う。
                if (TURN - angle < right_angle)
                {
                    right = i;
                    right_angle = TURN - angle;
                }
            }
            if (left == right || left_angle + right_angle >= HALF_TURN_LIMIT)
            {
                give_rest(1.0);
                return;
            }

            const Double2 a = ToDouble(positions[left]);
            const Double2 b = ToDouble(positions[right]);
            const double determinant = Cross(a, b);
            const double u = std::max(Cross(p, b) / determinant, 0.0);
            const double v = std::max(Cross(a, p) / determinant, 0.0);
            const double scale = std::max(u + v, 1.0);
            weights[left] = static_cast<float>(u / scale);
            weights[right] = static_cast<float>(v / scale);
            give_rest(std::max(1.0 - (u + v), 0.0));
        }

        void ComputeFreeformDirectionalWeights(std::span<const Float2> positions, const Float2& parameter,
                                               std::span<float> weights)
        {
            const bool is_nan = std::isnan(parameter.x) || std::isnan(parameter.y);
            const Double2 p = is_nan ? Double2{} : ToDouble(parameter);
            if (!std::isfinite(p.x) || !std::isfinite(p.y))
            {
                FillEqually(weights);
                return;
            }
            const double value_length = Length(p);
            for (size_t i = 0; i < positions.size(); ++i)
            {
                const Double2 own = ToDouble(positions[i]);
                const double own_length = Length(own);
                // 長さが 0 のものには向きが無い。
                const bool has_angle = own_length > 0.0 && value_length > 0.0;
                const double value_angle = has_angle ? Angle(own, p) : 0.0;
                double weight = 1.0 - std::abs(value_angle) / std::numbers::pi;
                for (size_t j = 0; j < positions.size(); ++j)
                {
                    const Double2 other = ToDouble(positions[j]);
                    const double other_length = Length(other);
                    const double average = (own_length + other_length) / 2.0;
                    if (i == j || average <= 0.0)
                    {
                        continue;
                    }
                    double line_angle = 0.0;
                    double angle = value_angle;
                    if (own_length <= 0.0)
                    {
                        line_angle = value_length > 0.0 ? Angle(p, other) : 0.0;
                    }
                    else if (other_length <= 0.0)
                    {
                        line_angle = value_angle;
                    }
                    else
                    {
                        line_angle = Angle(own, other);
                        angle = value_length > 0.0 ? value_angle : line_angle;
                    }
                    weight = std::min(weight, Falloff({(value_length - own_length) / average, angle},
                                                      {(other_length - own_length) / average, line_angle}));
                }
                weights[i] = static_cast<float>(std::max(weight, 0.0));
            }
            Normalize(weights);
        }

        void ComputeFreeformCartesianWeights(std::span<const Float2> positions, const Float2& parameter,
                                             std::span<float> weights)
        {
            if (std::isnan(parameter.x) || std::isnan(parameter.y))
            {
                FillEqually(weights);
                return;
            }
            constexpr float LARGEST = std::numeric_limits<float>::max();
            const Double2 p = {std::clamp(parameter.x, -LARGEST, LARGEST), std::clamp(parameter.y, -LARGEST, LARGEST)};
            for (size_t i = 0; i < positions.size(); ++i)
            {
                const Double2 own = ToDouble(positions[i]);
                double weight = 1.0;
                for (const Float2& other : positions)
                {
                    weight = std::min(weight, Falloff(Subtract(p, own), Subtract(ToDouble(other), own)));
                }
                weights[i] = static_cast<float>(std::max(weight, 0.0));
            }
            Normalize(weights);
        }
    }

    void ComputeBlendTreeWeights(const BlendTreeInput& input, std::span<float> weights)
    {
        std::ranges::fill(weights, 0.0f);
        if (weights.empty())
        {
            return;
        }
        if (input.type == Asset::BlendTreeType::Simple1D)
        {
            Compute1DWeights(input.thresholds, input.value.x, weights);
            return;
        }
        if (weights.size() == 1)
        {
            weights[0] = 1.0f;
            return;
        }
        switch (input.type)
        {
        case Asset::BlendTreeType::SimpleDirectional2D:
            ComputeSimpleDirectionalWeights(input.positions, input.value, weights);
            break;
        case Asset::BlendTreeType::FreeformDirectional2D:
            ComputeFreeformDirectionalWeights(input.positions, input.value, weights);
            break;
        case Asset::BlendTreeType::FreeformCartesian2D:
            ComputeFreeformCartesianWeights(input.positions, input.value, weights);
            break;
        case Asset::BlendTreeType::Simple1D:
            break;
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

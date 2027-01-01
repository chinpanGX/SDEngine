#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "Asset/AnimatorControllerFile.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Animation/AnimatorStateMachine.h"

namespace SDEngine::Scene
{
    // 1 つの木の子の値。並びは、どれも子と同じ。
    struct BlendTreeInput
    {
        Asset::BlendTreeType type = Asset::BlendTreeType::Simple1D;
        // 1D だけで使う。小さい順。
        std::span<const float> thresholds;
        std::span<const Float2> positions;
        Float2 value;
    };

    // 子の重みを weights に入れる。確保しない。どの値でも、数でない重みは出さない。
    // 1D で、値が 2 つ以上の同じしきい値と等しいときだけ、和が 1 を超える。
    // 2D の和は、いつも 1。値が子の位置と等しければ、その子が 1。同じ位置に子が 2 つ以上あるときだけ、
    // Freeform はその子で等しく分け、Simple Directional は先の子を 1 にする。
    void ComputeBlendTreeWeights(const BlendTreeInput& input, std::span<float> weights);

    // 1 つの状態の木。入れ子の木の子まで、1 つの葉の並びにする。
    class BlendTree
    {
      public:
        struct Leaf
        {
            // AnimatorControllerPlayback::motions の添字。
            uint32_t motion = 0;
            // クリップの長さ（秒）。0 より大きい。
            float length = 1.0f;
            // 負なら、後ろから前へ読む。
            float speed = 1.0f;
            float weight = 0.0f;
        };

        struct Clip
        {
            uint32_t motion = 0;
            float length = 0.0f;
        };

        // ここでだけ確保する。find_clip は、読めないクリップで空を返す。その子は使わない。
        void Build(std::span<const Asset::BlendTreeDesc> trees, int32_t root,
                   const std::function<std::optional<Clip>(const AssetRef&)>& find_clip);
        // 葉の重みと、1 周の長さを計算し直す。
        void Evaluate(std::span<const AnimatorParameterValue> parameters);
        // 葉の並びは、子の順に深さ優先でたどった順。
        [[nodiscard]] std::span<const Leaf> GetLeaves() const noexcept;
        // 秒。葉の重みの和が 0 なら 1。
        [[nodiscard]] float GetCycleLength() const noexcept;

      private:
        struct Node
        {
            Asset::BlendTreeType type = Asset::BlendTreeType::Simple1D;
            int32_t parameter_x = -1;
            int32_t parameter_y = -1;
            // 子の並びの中の範囲。
            uint32_t first_child = 0;
            uint32_t child_count = 0;
            float weight = 0.0f;
        };

        struct Child
        {
            bool is_leaf = false;
            // leaves か nodes の添字。
            uint32_t index = 0;
        };

        // 親が子より前。
        std::vector<Node> nodes;
        std::vector<Leaf> leaves;
        // 次の 4 つは同じ並び。木ごとの子が続いて並ぶ。
        std::vector<Child> children;
        std::vector<float> thresholds;
        std::vector<Float2> positions;
        std::vector<float> weights;
        float cycle_length = 1.0f;
    };
}

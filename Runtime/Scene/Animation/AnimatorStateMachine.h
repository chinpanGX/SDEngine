#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "Asset/AnimatorControllerFile.h"

namespace SDEngine::Scene
{
    struct AnimatorParameterValue
    {
        float float_value = 0.0f;
        int32_t int_value = 0;
        // Bool と Trigger。
        bool bool_value = false;

        bool operator==(const AnimatorParameterValue&) const = default;
    };

    struct AnimatorStatePlayback
    {
        // states の添字。-1 は、まだ動いていない。
        int32_t state = -1;
        // 1 周を 1 とした位置。くり返しでも戻さない。負にもなる。
        double progress = 0.0;

        bool operator==(const AnimatorStatePlayback&) const = default;
    };

    struct AnimatorStateMachineOutput
    {
        AnimatorStatePlayback current;
        // 遷移の途中だけ値がある。
        std::optional<AnimatorStatePlayback> next;
        // next を混ぜる割合。0〜1。
        float weight = 0.0f;
        // 真なら、混ぜる元は current の姿勢ではなく、止めた姿勢。
        bool blends_from_held_pose = false;
        // この更新で割り込み、遷移の途中になった。使う側は、前の更新で出した姿勢を、止めた姿勢として写す。
        // 割り込んだ更新で遷移が終わったら偽。混ぜる元が要らないため。
        bool should_hold_pose = false;
        // この更新で遷移が終わった。使う側は、Motion が空の状態の姿勢を、次の更新まで出さない。
        bool has_finished_transition = false;

        bool operator==(const AnimatorStateMachineOutput&) const = default;
    };

    // Animator Controller の状態遷移の計算。エンティティに触らず、同じ入力の並びなら同じ結果になる。
    class AnimatorStateMachine
    {
      public:
        // motion_lengths は、状態ごとの Motion の長さ（秒）。Motion が空の状態は 0 を渡す。
        // 0 以下と有限でない長さは、1 秒として扱う。ここでだけヒープを確保する。
        // new_layer は、動かすレイヤーの番号（0 が Base Layer）。
        // 既定の状態と遷移の行き先は、states の添字であること（読み込んだ Animator Controller は満たす）。
        void Reset(std::shared_ptr<const Asset::AnimatorControllerDesc> new_controller,
                   std::span<const float> motion_lengths, size_t new_layer = 0);
        // 状態、進み、パラメータを初めに戻し、残った頼みを捨てる。確保しない。
        void Restart();
        // 状態の 1 周の長さ（秒）を替える。進みは変えない。0 以下と有限でない長さは 1 秒。確保しない。
        // Reset のあとに呼ぶ。
        void SetCycleLength(int32_t state, float length);
        // delta_seconds に playback_speed を掛けて進める。どちらも、負の値と有限でない値は 0 として扱う。
        const AnimatorStateMachineOutput& Update(double delta_seconds, float playback_speed = 1.0f);

        // 次の 2 つは、次の Update で効く。あとに呼んだ 1 つだけが残る。state は、states の添字であること。
        // progress が空なら、今と同じ状態では続きから、違う状態では 0 から動く。
        void RequestPlay(int32_t state, std::optional<double> progress);
        // duration は、is_fixed_duration が真なら秒、偽なら元の状態の 1 周を 1 とした量。
        void RequestCrossFade(int32_t state, float duration, bool is_fixed_duration);

        [[nodiscard]] const AnimatorStateMachineOutput& GetOutput() const noexcept;
        // 並びは AnimatorControllerDesc::parameters と同じ。
        [[nodiscard]] std::span<const AnimatorParameterValue> GetParameters() const noexcept;
        [[nodiscard]] std::span<AnimatorParameterValue> GetParameters() noexcept;
        // 途中の遷移。controller の中を指す。
        // 遷移の途中でないときと、CrossFade で始めた遷移では nullptr。
        [[nodiscard]] const Asset::AnimatorTransitionDesc* GetActiveTransition() const noexcept;
        // 状態の姿勢を取る、クリップの位置（秒）。
        [[nodiscard]] double GetClipTime(const AnimatorStatePlayback& playback) const;
        // 1 周を 1 とした、0〜1 の位置。状態の Speed が負なら、後ろから数える。state が負なら 0。
        [[nodiscard]] double GetCyclePosition(const AnimatorStatePlayback& playback) const;

      private:
        // 1 回の更新で進みが変わった間 (from, to]。
        struct ProgressRange
        {
            double from = 0.0;
            double to = 0.0;
        };

        struct TransitionCandidate
        {
            // nullptr は、今の遷移に当たって、見るのをやめたこと。
            const Asset::AnimatorTransitionDesc* transition = nullptr;
            // Exit Time の点を過ぎた量（1 周が 1）。Exit Time が無ければ 0。
            double overshoot = 0.0;
        };

        struct PlayRequest
        {
            int32_t state = -1;
            std::optional<double> progress;
        };

        struct CrossFadeRequest
        {
            int32_t state = -1;
            float duration = 0.0f;
            bool is_fixed_duration = false;
        };

        // 途中の遷移の設定。
        struct ActiveTransition
        {
            // controller の中の遷移。CrossFade で始めたものは、controller に無いので nullptr。
            const Asset::AnimatorTransitionDesc* source = nullptr;
            float duration = 0.0f;
            bool has_fixed_duration = false;
            Asset::TransitionInterruptionSource interruption_source = Asset::TransitionInterruptionSource::None;
        };

        // controller の中を指す。Reset のあとに呼ぶ。
        [[nodiscard]] Asset::AnimatorLayerView GetStates() const;
        [[nodiscard]] double GetCycleLength(int32_t state) const;
        [[nodiscard]] double GetProgressSpeed(int32_t state) const;
        [[nodiscard]] double GetProgressDelta(int32_t state, double seconds) const;
        [[nodiscard]] bool AreConditionsMet(std::span<const Asset::AnimatorConditionDesc> conditions,
                                            std::span<const AnimatorParameterValue> values) const;
        [[nodiscard]] const Asset::AnimatorEntryTransitionDesc* FindEntry(
            std::span<const AnimatorParameterValue> values) const;
        [[nodiscard]] std::optional<TransitionCandidate> FindTransition(
            std::span<const Asset::AnimatorTransitionDesc> transitions, const ProgressRange& range,
            bool is_any_state) const;
        [[nodiscard]] std::optional<TransitionCandidate> FindInterruption(const ProgressRange& current_range,
                                                                          const ProgressRange& next_range) const;
        void StartTransition(const TransitionCandidate& candidate);
        void ApplyPlay(const PlayRequest& play);
        void ApplyCrossFade(const CrossFadeRequest& cross_fade, double seconds);
        void FinishTransition(const AnimatorStatePlayback& destination);
        void ConsumeTriggers(std::span<const Asset::AnimatorConditionDesc> conditions);
        void UpdateTransitionWeight();

        std::shared_ptr<const Asset::AnimatorControllerDesc> controller;
        size_t layer = 0;
        std::vector<float> cycle_lengths;
        std::vector<AnimatorParameterValue> initial_parameters;
        std::vector<AnimatorParameterValue> parameters;
        AnimatorStateMachineOutput output;
        // 遷移の途中だけ値がある。
        std::optional<ActiveTransition> active_transition;
        // Fixed Duration がオンなら秒、オフなら元の状態の 1 周を 1 とした量。
        double transition_elapsed = 0.0;
        // 次の Update で取り出す。
        std::variant<std::monostate, PlayRequest, CrossFadeRequest> request;
    };

    // parameter が範囲の外の条件は、満たさない。
    [[nodiscard]] bool EvaluateCondition(const Asset::AnimatorConditionDesc& condition,
                                         std::span<const Asset::AnimatorParameterDesc> descs,
                                         std::span<const AnimatorParameterValue> values);
}

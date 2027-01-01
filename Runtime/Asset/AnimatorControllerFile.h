#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // 番号は Unity と、エディタの AnimatorControllerData と同じ。
    enum class AnimatorParameterType : uint8_t
    {
        Float = 1,
        Int = 3,
        Bool = 4,
        Trigger = 9,
    };

    enum class AnimatorConditionMode : uint8_t
    {
        If = 1,
        IfNot = 2,
        Greater = 3,
        Less = 4,
        Equals = 6,
        NotEqual = 7,
    };

    enum class TransitionInterruptionSource : uint8_t
    {
        None = 0,
        CurrentState = 1,
        NextState = 2,
        CurrentStateThenNextState = 3,
        NextStateThenCurrentState = 4,
    };

    struct AnimatorParameterDesc
    {
        std::string name;
        AnimatorParameterType type = AnimatorParameterType::Float;
        float default_float = 0.0f;
        int32_t default_int = 0;
        // Trigger の初めの値にも使う。
        bool default_bool = false;

        bool operator==(const AnimatorParameterDesc&) const = default;
    };

    struct AnimatorConditionDesc
    {
        // parameters の添字。-1 は、いつも満たさない。
        int32_t parameter = -1;
        AnimatorConditionMode mode = AnimatorConditionMode::If;
        float threshold = 0.0f;

        bool operator==(const AnimatorConditionDesc&) const = default;
    };

    struct AnimatorTransitionDesc
    {
        static constexpr int32_t EXIT = -1;

        // states の添字か EXIT。
        int32_t destination = EXIT;
        std::vector<AnimatorConditionDesc> conditions;
        bool has_exit_time = true;
        float exit_time = 0.75f;
        bool has_fixed_duration = true;
        float duration = 0.25f;
        float offset = 0.0f;
        TransitionInterruptionSource interruption_source = TransitionInterruptionSource::None;
        bool ordered_interruption = true;
        bool can_transition_to_self = true;

        bool operator==(const AnimatorTransitionDesc&) const = default;
    };

    // 番号は Unity と同じ。4（Direct）は使わない。
    enum class BlendTreeType : uint8_t
    {
        Simple1D = 0,
        SimpleDirectional2D = 1,
        FreeformDirectional2D = 2,
        FreeformCartesian2D = 3,
    };

    struct BlendTreeChildDesc
    {
        // クリップ。blend_tree が 0 以上のときは空。両方とも空なら、Motion が無い。
        AssetRef motion;
        // blend_trees の添字。親より後ろにある。
        int32_t blend_tree = -1;
        float threshold = 0.0f;
        Float2 position;
        // 0 にはならない。子が木のときは使わない。
        float speed = 1.0f;

        bool operator==(const BlendTreeChildDesc&) const = default;
    };

    struct BlendTreeDesc
    {
        std::string name;
        BlendTreeType type = BlendTreeType::Simple1D;
        // parameters の Float の添字。-1 なら、子は使わない。parameter_y は、1D では -1。
        int32_t parameter_x = -1;
        int32_t parameter_y = -1;
        // ファイルの順。
        std::vector<BlendTreeChildDesc> children;

        bool operator==(const BlendTreeDesc&) const = default;
    };

    struct AnimatorStateDesc
    {
        std::string name;
        // blend_tree が 0 以上のときは空。両方とも空なら、Motion が無い。
        AssetRef motion;
        // 外の木の、blend_trees の添字。
        int32_t blend_tree = -1;
        float speed = 1.0f;
        // speed に掛ける、parameters の Float の添字。-1 は「なし」。
        int32_t speed_parameter = -1;
        bool loop = true;
        std::vector<AnimatorTransitionDesc> transitions;

        bool operator==(const AnimatorStateDesc&) const = default;
    };

    struct AnimatorEntryTransitionDesc
    {
        int32_t destination = 0;
        // 空なら、いつも満たす。
        std::vector<AnimatorConditionDesc> conditions;

        bool operator==(const AnimatorEntryTransitionDesc&) const = default;
    };

    // .controller の中の fileID。エディタに、状態と遷移を知らせるために使う。計算には使わない。
    struct AnimatorControllerIds
    {
        // どれも、同じレイヤーの同じ名前の並びと、同じ順と数。
        std::vector<int64_t> states;
        std::vector<int64_t> any_state_transitions;
        // 状態ごとの transitions。
        std::vector<std::vector<int64_t>> state_transitions;

        bool operator==(const AnimatorControllerIds&) const = default;
    };

    // 番号は Unity と同じ。
    enum class AnimatorLayerBlending : uint8_t
    {
        Override = 0,
        Additive = 1,
    };

    // 2 つ目からのレイヤー。1 つ目（Base Layer）は AnimatorControllerDesc が持つ。
    struct AnimatorLayerDesc
    {
        std::string name;
        // 収める前の値。
        float weight = 0.0f;
        AnimatorLayerBlending blending = AnimatorLayerBlending::Override;
        // 空なら、全部のボーンを動かす。
        AssetRef mask;
        std::vector<AnimatorStateDesc> states;
        std::vector<AnimatorTransitionDesc> any_state_transitions;
        std::vector<AnimatorEntryTransitionDesc> entry_transitions;
        int32_t default_state = -1;
        AnimatorControllerIds ids;

        bool operator==(const AnimatorLayerDesc&) const = default;
    };

    // Animator Controller（.controller）の中身。upper_layers のほかの状態と遷移は、Base Layer のもの。
    // 図の位置は持たない。位置だけの変更で、再生中の状態を初めに戻さないため。
    struct AnimatorControllerDesc
    {
        std::vector<AnimatorParameterDesc> parameters;
        std::vector<AnimatorStateDesc> states;
        std::vector<AnimatorTransitionDesc> any_state_transitions;
        std::vector<AnimatorEntryTransitionDesc> entry_transitions;
        // 状態が無ければ -1。
        int32_t default_state = -1;
        // 全部のレイヤーで 1 つの並び。2 つの状態が同じ木を指すときは、状態ごとに写しを持つ。
        std::vector<BlendTreeDesc> blend_trees;
        // 空なら、全部のボーンを動かす。
        AssetRef base_mask;
        // 使えないレイヤーも、番号がずれないように、状態を空にして残す。
        std::vector<AnimatorLayerDesc> upper_layers;
        // コードで組んだ Controller では空でよい。
        AnimatorControllerIds ids;

        bool operator==(const AnimatorControllerDesc&) const = default;
    };

    // 1 つのレイヤーの状態遷移。controller の中を指すので、使う所で受け取り、持ち続けない。
    struct AnimatorLayerView
    {
        std::span<const AnimatorStateDesc> states;
        std::span<const AnimatorTransitionDesc> any_state_transitions;
        std::span<const AnimatorEntryTransitionDesc> entry_transitions;
        int32_t default_state = -1;
    };

    // layer は、0 が Base Layer、1 からが upper_layers。範囲の中であること。
    [[nodiscard]] AnimatorLayerView GetLayer(const AnimatorControllerDesc& controller, size_t layer);

    struct AnimatorControllerFile
    {
        AnimatorControllerDesc desc;
        // Console に出す文。使えない所を直して読んだときに、直した所ごとに 1 件。
        std::vector<std::string> warnings;
    };

    struct AnimatorControllerError
    {
        std::string message;
        // 読めなかったドキュメントの区切りの行（1 から）。ファイルの行に結び付かないときは 0。
        uint32_t line = 0;
    };

    // Animator Controller の YAML を読む。無い項目と空の項目は既定の値。
    // YAML の形が違うときと、値が読めないときは AnimatorControllerError。形は合っているが使えない所（行き先の無い
    // 遷移、同じ名前のパラメータなど）は、捨てるか直して warnings に入れる。
    // エラーにする決まりは、エディタの AnimatorControllerSerializer と同じにする（違うと、エディタで開けるのに
    // 動かないファイルができるため）。
    [[nodiscard]] Result<AnimatorControllerFile, AnimatorControllerError> LoadAnimatorController(std::string_view yaml);

    [[nodiscard]] Result<AnimatorControllerFile, AnimatorControllerError> LoadAnimatorControllerFile(
        const std::filesystem::path& path);
}

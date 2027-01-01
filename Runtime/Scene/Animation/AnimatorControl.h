#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // 名前から作る番号。作るときだけ文字列を読む。スクリプトは、static const の変数に 1 回だけ作って使い回す。
    class AnimatorId
    {
      public:
        explicit AnimatorId(std::string_view name) noexcept;
        bool operator==(const AnimatorId&) const = default;
        [[nodiscard]] uint64_t GetValue() const noexcept;

      private:
        uint64_t value;
    };

    struct AnimatorStateInfo
    {
        AnimatorId name;
        // 1 周を 1 とした位置。くり返しでも戻さない。
        double progress = 0.0;
    };

    // Animator を 1 つ動かす入口。値を持たないので、その場で作って使う。覚えておかない。
    // メインスレッドで、システムの Update から呼ぶ。AnimatorSystem より前に呼べば、同じフレームに効く。
    // 使えない相手と、無い名前では、警告を出して何もしない。読む関数は 0、偽、空を返す。
    // 無効なエンティティに書いた値と頼みは残らない。
    // layer は、レイヤーの一覧の上から 0、1、2…。無い番号は、無い名前と同じ扱い。
    // std::string_view を受ける形は、AnimatorId の形と同じ動きで、警告に名前が出る。
    class AnimatorControl
    {
      public:
        // その名前の状態を持つ、番号が一番小さいレイヤー。
        static constexpr int32_t ANY_LAYER = -1;

        AnimatorControl(Scene& target_scene, Entity target_entity);

        void SetFloat(AnimatorId parameter, float value);
        void SetFloat(std::string_view parameter, float value);
        void SetInteger(AnimatorId parameter, int32_t value);
        void SetInteger(std::string_view parameter, int32_t value);
        // Bool の関数と Trigger の関数は、どちらの種類のパラメータにも使える。
        void SetBool(AnimatorId parameter, bool value);
        void SetBool(std::string_view parameter, bool value);
        void SetTrigger(AnimatorId parameter);
        void SetTrigger(std::string_view parameter);
        void ResetTrigger(AnimatorId parameter);
        void ResetTrigger(std::string_view parameter);
        [[nodiscard]] float GetFloat(AnimatorId parameter) const;
        [[nodiscard]] float GetFloat(std::string_view parameter) const;
        [[nodiscard]] int32_t GetInteger(AnimatorId parameter) const;
        [[nodiscard]] int32_t GetInteger(std::string_view parameter) const;
        [[nodiscard]] bool GetBool(AnimatorId parameter) const;
        [[nodiscard]] bool GetBool(std::string_view parameter) const;

        // 次の 3 つは、次の更新で効く。同じ更新までに何度も呼んだら、最後の 1 つだけが効く。
        // progress が空なら、今と同じ状態では続きから、違う状態では 0 から動く。
        // 最後の 1 つは、レイヤーごとに残る。
        void Play(AnimatorId state, std::optional<float> progress = std::nullopt, int32_t layer = ANY_LAYER);
        void Play(std::string_view state, std::optional<float> progress = std::nullopt, int32_t layer = ANY_LAYER);
        // duration は、元の状態の 1 周に対する割合。元の状態の Speed が 0 なら、混ぜる割合は増えない。
        void CrossFade(AnimatorId state, float duration, int32_t layer = ANY_LAYER);
        void CrossFade(std::string_view state, float duration, int32_t layer = ANY_LAYER);
        // duration は秒。状態の Speed は効かない。
        void CrossFadeInFixedTime(AnimatorId state, float duration, int32_t layer = ANY_LAYER);
        void CrossFadeInFixedTime(std::string_view state, float duration, int32_t layer = ANY_LAYER);

        // 動いていなければ空。
        [[nodiscard]] std::optional<AnimatorStateInfo> GetCurrentState(int32_t layer = 0) const;
        // 遷移の途中でなければ空。
        [[nodiscard]] std::optional<AnimatorStateInfo> GetNextState(int32_t layer = 0) const;
        [[nodiscard]] bool IsInTransition(int32_t layer = 0) const;

        // 0 の重みは、いつも 1。値は収めずに覚える。使うときに、Override は 0〜1 に、Additive は 0 以上に収める。
        // 次の更新で効く。
        void SetLayerWeight(int32_t layer, float weight);
        [[nodiscard]] float GetLayerWeight(int32_t layer) const;

      private:
        Scene& scene;
        Entity entity;
    };
}

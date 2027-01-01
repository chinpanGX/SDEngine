#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::Scene
{
    class PlayController;
    class SceneHolder;
    struct AnimatorControllerPlayback;
}

namespace SDEngine::EditorLink
{
    // Animator のパネルの購読と、再生中のパラメータの書き込みの受け口。メインスレッドだけで使う。
    // 購読したエンティティの、今の状態、遷移の進み、パラメータの値を送る。購読が空のあいだは、何も送らず、
    // 確保もしない。
    class AnimatorStateService
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;
        using Clock = std::chrono::steady_clock;

        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        // scene_holder と play_controller は、呼ぶ側が持ち続ける。
        AnimatorStateService(SendFunction send, Scene::SceneHolder& scene_holder,
                             const Scene::PlayController& play_controller);

        // Animator のメッセージなら処理して true。ほかは何もせず false。
        bool HandleMessage(const Envelope& envelope);
        // システムの更新のあとに、毎フレーム呼ぶ。その更新の結果を送るため。
        // 前に送ってから MIN_INTERVAL たち、前に送った値と違うときだけ送る。停止中は送らない。
        void Update(Clock::time_point now);

      private:
        // 動いている Controller の再生。エンティティ、再生、Controller、状態のどれかが無ければ nullptr。
        [[nodiscard]] Scene::AnimatorControllerPlayback* FindPlayback(std::string_view entity) const;
        void WriteParameter(const SetAnimatorParameter& message) const;

        SendFunction send;
        Scene::SceneHolder* scene_holder;
        const Scene::PlayController* play_controller;
        // 購読しているエンティティ。エディタが送った文字のまま返す。空なら購読していない。
        std::string subscribed;
        std::optional<Clock::time_point> last_sent_time;
        std::optional<AnimatorStateChanged> last_sent;
    };
}

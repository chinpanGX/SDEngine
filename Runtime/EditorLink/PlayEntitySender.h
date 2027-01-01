#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "Core/Guid.h"
#include "EditorLink/Protocol/Envelope.h"
#include "Scene/PlayState.h"

namespace SDEngine::Scene
{
    class Entity;
    class Scene;
}

namespace SDEngine::EditorLink
{
    // entity の持つコンポーネントを、型名から、シーンに保存する形の JSON へのオブジェクトにする。
    // 保存と通信の対象外の型（EntityGuid、Parent、Children）は入れない。
    // only が空でなければ、そこにある型名だけを入れる。
    [[nodiscard]] nlohmann::json CollectComponents(const Scene::Entity& entity,
                                                   std::span<const std::string_view> only = {});

    // 再生中に 1 つだけ選んだエンティティのコンポーネントと値を、エディタの Inspector へ送る。
    // メインループから、PlayHierarchySender::Update のすぐあとに、フレームごとに Update を呼ぶ。
    // エディタが、木を先に受け取るため。
    // 送るのは、選んだ直後と、値が変わったとき。変わったときは MIN_INTERVAL に 1 回まで。
    // 選んでいないときと、変わっていないときは、送らず、ヒープも確保しない。
    // 時刻は引数で受け取り、テストで進められる。
    class PlayEntitySender
    {
      public:
        using Clock = std::chrono::steady_clock;
        using SendFunction = std::function<void(const Envelope&)>;

        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        explicit PlayEntitySender(SendFunction send);

        // 停止中と、選択が 1 つでないときは、送らずに控えを捨てる。送ったら true。
        bool Update(Clock::time_point now, Scene::Scene& scene, std::span<const Guid> selection,
                    Scene::PlayState state);

      private:
        // 前に見たエンティティ 1 つの、変更の番号。
        struct Stamp
        {
            Guid id;
            uint64_t revision = 0;

            [[nodiscard]] bool operator==(const Stamp&) const = default;
        };

        void Forget();
        // 自分、直接の親、…、根の順に、変更の番号を stamps に入れる。
        static void CollectStamps(Scene::Scene& scene, const Scene::Entity& entity, std::vector<Stamp>& stamps);

        SendFunction send;
        bool has_target = false;
        std::optional<Clock::time_point> last_compared;
        // 先頭が自分。変わらないフレームで確保しないために、2 つを使い回す。
        std::vector<Stamp> stamps;
        std::vector<Stamp> current_stamps;
        // 前に送った本文。番号だけが進んで値が同じときに、送らないため。
        nlohmann::json sent_body;
    };
}

#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Core/Guid.h"
#include "EditorLink/Protocol/Envelope.h"
#include "Scene/PlayState.h"

namespace SDEngine::Scene
{
    class ComponentOps;
    class Entity;
    class Scene;
    class SceneManager;
}

namespace SDEngine::EditorLink
{
    // 実行中のエンティティの木を、エディタの Hierarchy へ送る。前に送った控えと比べ、変わった分だけを PlayHierarchy
    // にする。メインループから、エンティティの生成と削除を済ませたあとに、フレームごとに Update を呼ぶ。
    // 比べるのは MIN_INTERVAL に 1 回まで。変わっていなければ、送らず、ヒープも確保しない。
    // 時刻は引数で受け取り、テストで進められる。
    class PlayHierarchySender
    {
      public:
        using Clock = std::chrono::steady_clock;
        using SendFunction = std::function<void(const Envelope&)>;

        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};
        // 1 つのメッセージに入れるエンティティの上限。フレームの大きさの上限より、十分に小さくするため。
        static constexpr uint32_t MAX_ENTITIES_PER_MESSAGE = 4000;

        explicit PlayHierarchySender(SendFunction send);

        // 停止中は控えを捨てる（次の再生で、全部を送り直すため）。送ったら true。
        // 読むだけで、エンティティの世代番号は進めない。
        bool Update(Clock::time_point now, Scene::Scene& scene, const Scene::SceneManager& scene_manager,
                    Scene::PlayState state);

      private:
        // 前に送った 1 件。
        struct Record
        {
            Guid id;
            Guid parent;
            int32_t scene = 0;
            // 兄弟の中の位置。根は、見出しの順に並べた全部の根の中の位置。
            int32_t index = 0;
            uint64_t revision = 0;
            std::string name;
            bool is_active = true;
            uint64_t type_hash = 0;
        };

        struct Header
        {
            int32_t handle = 0;
            std::string name;
            bool is_loaded = true;
            bool is_active = false;
        };

        struct Visit
        {
            Guid id;
            Guid parent;
            int32_t scene = 0;
            int32_t index = 0;
        };

        void CollectTypes();
        void ResolveRootScenes(Scene::Scene& scene, const Scene::SceneManager& scene_manager);
        [[nodiscard]] bool AreHeadersSame(const Scene::SceneManager& scene_manager) const;
        [[nodiscard]] bool IsTreeSame(Scene::Scene& scene, const Scene::SceneManager& scene_manager);
        void Rebuild(Scene::Scene& scene, const Scene::SceneManager& scene_manager, bool is_reset);
        [[nodiscard]] uint64_t HashTypes(const Scene::Entity& entity) const;

        // 見出しの順に、根から深さ優先でたどる。visit が偽を返したら、そこでやめて偽を返す。
        template <typename Visitor>
        bool Walk(Scene::Scene& scene, const Scene::SceneManager& scene_manager, Visitor&& visit);

        SendFunction send;
        std::optional<Clock::time_point> last_checked;
        bool has_snapshot = false;
        uint64_t scene_id = 0;
        std::vector<Header> headers;
        std::vector<Record> records;
        // 保存するコンポーネントの型（EntityInfo を除く）。再生を始めたときに作る。
        std::vector<const Scene::ComponentOps*> types;
        // たどる作業用。変わらないフレームで確保しないために、使い回す。
        std::vector<int32_t> root_scenes;
        std::vector<Visit> stack;
        bool has_persistent_root = false;
    };
}

#pragma once

#include <concepts>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "Core/Result.h"
#include "Scene/Entity.h"
#include "Scene/EntityCommandBuffer.h"
#include "Scene/RenderSettings.h"
#include "Scene/SceneError.h"
#include "Scene/UI/UiInputRect.h"
#include "Scene/UI/UiScreenSize.h"

namespace SDEngine::Asset
{
    struct PhysicsManagerSettings;
}

namespace SDEngine::Scene
{
    class AudioScene;
    class ParticleScene;
    class PhysicsScene;

    // エンティティとコンポーネントのワールド。EnTT の registry を中に持つ薄いラッパ。
    // Entity が指すので、コピーも移動もしない。
    class Scene
    {
      public:
        Scene();
        Scene(const Scene&) = delete;
        Scene& operator=(const Scene&) = delete;
        Scene(Scene&&) = delete;
        Scene& operator=(Scene&&) = delete;
        // PhysicsScene、AudioScene、ParticleScene の定義をこのヘッダに読ませないために、.cpp に置く。
        ~Scene();

        // 生きているエンティティと同じ GUID は DuplicateGuid で断る。
        // 削除したあとに同じ GUID で作るのは許す（Undo で同じ ID を復元する）。
        [[nodiscard]] Result<Entity, SceneError> CreateEntity(const Guid& guid);

        // 子孫も消す。無効な Entity や、別の Scene の Entity を渡すのはバグとして止める。
        void DestroyEntity(Entity entity);

        // child を parent の子にして、兄弟の index 番目に入れる（index が兄弟の数以上なら末尾）。すでに子なら並べ替え。
        // 親子が輪になる（parent が child 自身か子孫）ときは HierarchyCycle で断り、何も変えない。
        // 無効な Entity や、別の Scene の Entity を渡すのはバグとして止める。
        [[nodiscard]] Result<void, SceneError> SetParent(Entity child, Entity parent, uint32_t index);

        // child を根にして、根の並びの index 番目に入れる（index が根の数以上なら末尾）。
        void MoveToRoot(Entity child, uint32_t index);

        // root と子孫の全部に、切り替えで消さない印を付ける。属する Scene は、root から分かる。
        // 無効な Entity や、根でない Entity を渡すのはバグとして止める。
        static void MarkPersistent(Entity root);

        // root と子孫に、来たシーンの印を付ける。root は、生きている根。
        static void MarkLoadIndex(Entity root, uint32_t load_index);

        // 印の無いエンティティと、貯めた生成のうち入る先の決まっていないものに、load_index を付ける。
        // 今のシーンを替える前に呼ぶ。印の無いものは、今のシーンの物として扱うため。
        // 印の部品を足すので、ForEach<SceneMembership> の中からは呼ばない。
        void AssignUnmarked(uint32_t load_index);

        // 根のエンティティの並び順（Hierarchy の一番上）。次にシーンを変えるまで使える。
        [[nodiscard]] std::span<const Guid> GetRootGuids() const noexcept;

        [[nodiscard]] std::optional<Entity> FindEntity(const Guid& guid);

        // Entity::GetPickId の番号から、生きているエンティティを引く。0、削除済み、世代が違う（同じ場所に作り直した）
        // 番号は nullopt（ID バッファの古い画素が、別のエンティティを指さないため）。
        [[nodiscard]] std::optional<Entity> FindEntityByPickId(uint32_t pick_id);

        [[nodiscard]] uint32_t GetEntityCount() const noexcept;

        // システムの Update の中から呼ぶ、エンティティの生成と削除。その場では何も変えず、FlushEntityCommands
        // まで貯める（Update の中では、エンティティを増減できないため）。
        // Instantiate は、Prefab を展開した根のエンティティの GUID をすぐ返す。position と rotation は、親から
        // 見た値。parent が空の GUID なら根に置く。Destroy は、子孫ごと消す。
        [[nodiscard]] Guid Instantiate(const Guid& prefab, const Vector3& position, const Quaternion& rotation,
                                       const Guid& parent);
        void Destroy(const Guid& entity);

        // 貯めた生成と削除を行う。すべてのシステムの Update が終わったあとに、フレームごとに 1 回呼ぶ。
        // ForEach の中からは呼ばない。prefabs は、シーンの読み込みと同じもの。貯めたものが無ければ、何もしない。
        void FlushEntityCommands(const Asset::PrefabTextSource& prefabs, const Asset::ScriptTypeSource& scripts = {});

        // この Scene を区別する番号（プロセスの中で重ならない）。digest のキャッシュが、別の Scene
        // の値を使わないために読む。
        [[nodiscard]] uint64_t GetId() const noexcept;

        // シーンの描画の設定（RenderSettings）。
        [[nodiscard]] const RenderSettings& GetRenderSettings() const noexcept
        {
            return this->render_settings;
        }
        void SetRenderSettings(const RenderSettings& settings) noexcept
        {
            this->render_settings = settings;
        }

        // UI を置く画面の大きさ（px）。UI の配置が毎フレーム読む。動かし方ごとに外から入れる値で、
        // シーンのファイルにも digest にも入れない。
        [[nodiscard]] UiScreenSize GetUiScreenSize() const noexcept
        {
            return this->ui_screen_size;
        }
        void SetUiScreenSize(UiScreenSize size) noexcept
        {
            this->ui_screen_size = size;
        }

        // 入力の座標の中で、UI を置く画面を出している範囲。UI の当たり判定が、マウスの位置を画面の px
        // に直すために読む。 画面の大きさと同じく、外から入れる値で、シーンのファイルにも digest にも入れない。
        [[nodiscard]] UiInputRect GetUiInputRect() const noexcept
        {
            return this->ui_input_rect;
        }
        void SetUiInputRect(const UiInputRect& rect) noexcept
        {
            this->ui_input_rect = rect;
        }

        // プロジェクトの重力。フレームの初めに外から入れる値で、シーンのファイルにも digest にも入れない。
        [[nodiscard]] Vector3 GetGravity() const noexcept
        {
            return this->gravity;
        }
        void SetGravity(const Vector3& value) noexcept
        {
            this->gravity = value;
        }

        // 今動いている段階の経過時間（秒）。FixedUpdate では 1 刻みの時間。システムを動かしていないあいだは 0。
        // SystemRunner が入れる値で、シーンのファイルにも digest にも入れない。
        [[nodiscard]] float GetStageDeltaSeconds() const noexcept
        {
            return this->stage_delta_seconds;
        }
        void SetStageDeltaSeconds(float value) noexcept
        {
            this->stage_delta_seconds = value;
        }

        // 型の名前とフィールドの名前で指した、固定の値。値があるあいだ、その型のシステムは値を進めず、この値にする
        // （Time Of Day の時刻）。ヘッドレスの検証のための状態で、シーンのファイルには書かない。
        // 読むほうは毎フレーム呼べる（ヒープを確保しない）。同じ名前にもう一度書くと、値が替わる。
        [[nodiscard]] std::optional<float> GetFixedFloatField(std::string_view type_name,
                                                              std::string_view field_name) const noexcept;
        void SetFixedFloatField(std::string_view type_name, std::string_view field_name, float value);

        // 物理の世界と、エンティティと体の対応。物理の部品が出てくるまで作らないので、作っていなければ nullptr。
        // Scene と一緒に捨てる（停止の全体送りで Scene を入れ替えると、速度も残らない）。
        [[nodiscard]] PhysicsScene* GetPhysicsScene() noexcept;
        [[nodiscard]] PhysicsScene& GetOrCreatePhysicsScene();

        // 物理の部品（Rigidbody、Collider、EntityInfo、Parent、Children）を足す、消す、Get するたびと、
        // エンティティを消すたびに進む番号。1 から始まる。Transform の書き換えでは進まない。
        // 物理の検索が、世界と合わせ直すかを決めるために読む。
        [[nodiscard]] uint64_t GetPhysicsRevision() const noexcept
        {
            return this->physics_revision;
        }

        // 再生中のフレームのあいだだけ、SystemRunner が入れる。ほかのときは nullptr。
        // 最初の刻みより前の物理の検索が、世界を作るときに使う。
        void SetPlayPhysicsSettings(const Asset::PhysicsManagerSettings* settings) noexcept
        {
            this->play_physics_settings = settings;
        }

        [[nodiscard]] const Asset::PhysicsManagerSettings* GetPlayPhysicsSettings() const noexcept
        {
            return this->play_physics_settings;
        }

        // Audio Source のエンティティと声の対応。再生中に Audio Source が出てくるまで作らないので、作っていなければ
        // nullptr。Scene と一緒に捨てる（停止の全体送りで Scene を入れ替えると、鳴っていた音も止まる）。
        [[nodiscard]] AudioScene* GetAudioScene() noexcept;
        [[nodiscard]] AudioScene& GetOrCreateAudioScene();

        // Particle System のエンティティと、粒の対応。再生中に Particle System が出てくるまで作らないので、
        // 作っていなければ nullptr。Scene と一緒に捨てる（停止の全体送りで Scene を入れ替えると、粒も消える）。
        [[nodiscard]] ParticleScene* GetParticleScene() noexcept;
        [[nodiscard]] ParticleScene& GetOrCreateParticleScene();

        // T を持つエンティティが 1 つでもあるか。ヒープを確保しない。
        template <typename T>
            requires Component<T>
        [[nodiscard]] bool HasAny()
        {
            // const でない storage<T>() は、初めて調べた型の入れ物を作る。固定の刻みは描くフレームよりまれに来るので、
            // 初めて調べるのが、起動してしばらくあとのフレームになることがある。
            const auto* const storage = std::as_const(this->registry).storage<T>();
            return storage != nullptr && !storage->empty();
        }

        // T を持つエンティティを、T が追加された順に function(Entity) へ渡す。T を消すと、最後に追加した 1 つが空いた
        // 位置に入るので、消したあとの順番は追加順と変わることがある。
        // function の中で T の追加と削除、エンティティの作成と削除はしない。ヒープを確保しない。
        template <typename T, typename Function>
            requires Component<T> && std::invocable<Function&, Entity>
        void ForEach(Function&& function)
        {
            // EnTT の begin() は新しい方から回るので、古い方から回すために rbegin() を使う。
            // storage<T>() 自体の rbegin() は、エンティティではなく T の値を回る。
            const entt::sparse_set& storage = this->registry.storage<T>();
            for (auto it = storage.rbegin(); it != storage.rend(); ++it)
            {
                function(Entity(*this, *it));
            }
        }

      private:
        friend class Entity;

        // 親（または根の並び）から外す。Parent と、空になった Children を消す。
        void Detach(Entity entity);

        // top と子孫の、来たシーンの印（SceneMembership）を load_index にする。nullopt なら印を外す。
        // もう同じ印のエンティティには書かない。
        void WriteMembership(Entity top, std::optional<uint32_t> load_index);

        // Entity の世代番号に使う通し番号（EntityRevision）。1 から。
        uint64_t next_revision = 1;
        uint64_t physics_revision = 1;
        const Asset::PhysicsManagerSettings* play_physics_settings = nullptr;
        uint64_t id = 0;
        RenderSettings render_settings;
        UiScreenSize ui_screen_size;
        UiInputRect ui_input_rect;
        Vector3 gravity{0.0f, -9.81f, 0.0f};
        float stage_delta_seconds = 0.0f;
        struct FixedFloatField
        {
            std::string type_name;
            std::string field_name;
            float value = 0.0f;
        };
        // 数個までなので、並びを端から探す。
        std::vector<FixedFloatField> fixed_float_fields;

        entt::registry registry;
        // GUID から entity を引く表。entity から GUID は EntityGuid で引く。
        std::unordered_map<Guid, entt::entity, GuidHash> entities;
        std::vector<Guid> root_order;
        EntityCommandBuffer entity_commands;
        // registry を読む体の記録を持つので、registry より先に捨てる（後ろに置く）。
        std::unique_ptr<PhysicsScene> physics_scene;
        std::unique_ptr<AudioScene> audio_scene;
        std::unique_ptr<ParticleScene> particle_scene;
    };
}

#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "Asset/SceneFile.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    class Scene;

    // システムの Update の中から頼まれた、エンティティの生成と削除を貯める。
    // Update の中（Scene::ForEach の中を含む）ではエンティティを増減できないので、すべてのシステムが終わった
    // 区切りで Flush がまとめて行う。貯めるものが無いフレームは、ヒープを確保しない。
    class EntityCommandBuffer
    {
      public:
        // 生成を貯めて、根になるエンティティの GUID をすぐ返す（エンティティができるのは Flush のあと）。
        // position と rotation は、親から見た値（Transform の local）。拡大は Prefab のまま。
        // parent が空の GUID なら根に置く。Flush のときに parent が無ければ、警告を出して根に置く。
        [[nodiscard]] Guid Instantiate(const Guid& prefab, const Vector3& position, const Quaternion& rotation,
                                       const Guid& parent);

        // 削除を貯める。Flush のときに無いエンティティ（すでに消えた、親ごと消えた）は、何もしない。
        // 同じフレームに Instantiate が返した GUID も渡せる。
        void Destroy(const Guid& entity);

        // 貯めた生成をすべて行ってから、貯めた削除を行う（子孫ごと消す）。
        // 生成は、シーンの読み込みと同じ Prefab の展開を通る。元の Prefab が引けないときは、読み込みと同じく
        // 「Missing Prefab」になる。作れなかった生成は、エラーのログを出して、作りかけを残さず捨てる。
        void Flush(Scene& scene, const Asset::PrefabTextSource& prefabs, const Asset::ScriptTypeSource& scripts = {});

        // 貯めた生成のうち、入る先のシーンがまだ決まっていないものを、load_index のシーンに入れる。
        // 今のシーンを替える前に呼ぶ。替える前に頼まれた生成を、前のシーンの物にするため。
        void AssignUnmarked(uint32_t load_index) noexcept;

      private:
        struct InstantiateCommand
        {
            int64_t instance_file_id = 0;
            Guid entity;
            Guid prefab;
            Vector3 position;
            Quaternion rotation;
            Guid parent;
            // 入る先のシーンの印。空なら、Flush のときの今のシーンに入る（印を付けない）。
            std::optional<uint32_t> load_index;
        };

        // 生成ごとに違う fileID を作るための通し番号。Scene を作り直すと 1 に戻るので、再生し直しても
        // 同じ GUID になる。
        uint64_t next_instance = 1;
        std::vector<InstantiateCommand> instantiates;
        std::vector<Guid> destroys;
        // 失敗した生成の作りかけを消すための、その生成が作るエンティティの一覧。
        std::vector<Guid> created;
    };
}

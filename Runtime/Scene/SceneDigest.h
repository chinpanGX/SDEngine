#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Core/Guid.h"
#include "Scene/DocumentDigest.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    // エディタとランタイムのワールドが同じかを確かめる値（21_通信と同期 3.4 節の digest、N-21-03）。
    struct SceneDigest
    {
        uint32_t entity_count = 0;
        uint64_t value = 0;

        [[nodiscard]] bool operator==(const SceneDigest&) const = default;
    };

    // エンティティごとのハッシュの控え（N-21-03）。同じ Scene に対して使い回すと、世代番号（Entity::GetRevision）、
    // 親、兄弟の位置が変わったエンティティだけ計算し直し、合計から古い値を引いて新しい値を足す。
    // 別の Scene や、参照のフィールドの登録が違う DocumentDigestRegistry で呼ぶと、控えを捨てて作り直す。
    // 変更の検出は世代番号だけに頼る。検出の仕方を変えるときは、EntityEntry の比べる項目と HasChanged を直す。
    class SceneDigestCache
    {
      public:
        // 控えを捨てる。次の計算は全エンティティを計算し直す。
        void Clear();

        // 直近の計算で、計算し直したエンティティの数（測定とテスト用）。
        [[nodiscard]] uint32_t GetRecomputedCount() const noexcept;

      private:
        friend SceneDigest ComputeSceneDigest(Scene&, const DocumentDigestRegistry*, SceneDigestCache*);

        // ドキュメントを指す参照（種類と GUID）。
        using DocumentReference = std::pair<std::string, std::string>;

        struct EntityEntry
        {
            uint64_t revision = 0;
            Guid parent;
            uint32_t sibling_index = 0;
            // mix64 を掛けたあとの、合計に足した値。
            uint64_t mixed = 0;
            // 参照の候補（登録された種類かどうかは、集めるときに見る）。
            std::vector<DocumentReference> references;
            // 最後に見た計算の番号。これが古いままのエンティティは、消えている。
            uint64_t pass = 0;

            [[nodiscard]] bool HasChanged(uint64_t current_revision, const Guid& current_parent,
                                          uint32_t current_sibling_index) const noexcept;
        };

        uint64_t scene_id = 0;
        uint64_t reference_stamp = 0;
        uint64_t pass = 0;
        uint64_t sum = 0;
        uint32_t recomputed = 0;
        std::unordered_map<Guid, EntityEntry, GuidHash> entries;
    };

    // エンティティ数と、各エンティティのハッシュを mix64 したものの 64 bit の wrapping 加算（順序に依存しない）。
    // 対象は、保存されるエンティティの型情報のフィールド（EntityInfo と Transform は、持っていなければ既定値）、
    // 親子と兄弟の並び順、参照の GUID、参照している ドキュメントの digest。runtime_only
    // の型と、型情報に無い値は含めない。 値のバイト列は DigestBytes のとおり。C# の SceneDigest.Compute
    // と同じ手順で、共有のテスト用データで一致を確かめる（X-17）。 docs が null のときは、ドキュメントを含めない。
    // cache があれば、変わったエンティティだけ計算し直す（結果は cache が無いときと同じ）。
    [[nodiscard]] SceneDigest ComputeSceneDigest(Scene& scene, const DocumentDigestRegistry* docs = nullptr,
                                                 SceneDigestCache* cache = nullptr);
}

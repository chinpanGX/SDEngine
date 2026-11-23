#pragma once

#include <functional>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Core/Guid.h"
#include "RenderPipeline/Volume/VolumeInput.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine::Asset
{
    class AssetRegistry;
}

namespace SDEngine
{
    // Volume の profile の値（Profile の GUID の文字列。FR-PRJ-05、D-VOL-11）から、読み込み済みの Profile を返す。
    // 無いときと、読めていないときは null。Profile の読み込みと持ち主は FR-VOL-02 が決めるまで、呼び出し側が持つ。
    // 値は、GUID でなくパスのときもある（読み込み済みの Profile をパスで引く呼び出し側と、テスト用）。
    using VolumeProfileResolver = std::function<const RenderPipeline::VolumeProfile*(std::string_view reference)>;

    // 読み込み済みの Profile を、ファイルのパス（プロジェクトの根からの / 区切り）で返す。無いときは null。
    using VolumeProfileByPath = std::function<const RenderPipeline::VolumeProfile*(std::string_view path)>;

    // GUID の参照で引く VolumeProfileResolver を作る。GUID を AssetRegistry でパスにしてから by_path で引く。
    // GUID でない値（パスで保存した古い値、空）と、表に無い GUID は「見つからない」として null（D-PH-15）。
    // registry は、返した関数より長く生きていること（Scan のあとに表が変わっても、都度引く）。
    [[nodiscard]] VolumeProfileResolver MakeGuidProfileResolver(const Asset::AssetRegistry& registry,
                                                                VolumeProfileByPath by_path);

    // 毎フレーム、ECS の Volume と、そのエンティティの Layer と有効、ワールド行列を、VolumeInput の列にする。
    // RenderPipeline が Scene を参照しないよう、Runtime.exe がつなぐ（D-ENG-52。FR-ECS-04 で、描画データの取り出しの
    // システムに移す）。out は使い回し、定常状態ではヒープを確保しない（新しい Volume が現れたフレームを除く）。
    //
    // 登録順（13_Volume §3.1、§3.2）は「Volume が有効になった順」。Volume ごとに、有効になった時点で単調に増える番号を
    // 持つ。Volume を追加したとき、enabled が false から true になったとき、エンティティが active になったときに、
    // 新しい番号を振る。シーンの読み込みでは、最初の Build が ECS の並び（ファイルの並び順）で番号を振る。
    // ほかの Volume を消しても、残りの番号は変わらない。有効になったことは Build のたびの比較で見つけるので、
    // 2 回の Build のあいだに有効を外して戻したものは変わらない扱いになる。
    class VolumeInputBuilder
    {
      public:
        void Build(Scene::Scene& scene, const VolumeProfileResolver& resolve_profile,
                   std::vector<RenderPipeline::VolumeInput>& out);

      private:
        struct Entry
        {
            uint32_t order = 0;
            bool was_enabled = false;
            uint64_t last_seen = 0;
        };

        // エンティティの GUID から、登録順の番号を引く表。
        std::unordered_map<Guid, Entry, GuidHash> entries;
        uint32_t next_order = 0;
        uint64_t frame = 0;
    };
}

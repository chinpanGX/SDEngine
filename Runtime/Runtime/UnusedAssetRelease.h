#pragma once

#include <cstdint>
#include <vector>

#include "Core/Reflection/ValueTypes.h"
#include "RenderPipeline/MaterialCache.h"

namespace SDEngine
{
    class ModelLibrary;
    struct RenderExtractContext;

    namespace Scene
    {
        class Scene;
        class SceneManager;
    }
    namespace RenderPipeline
    {
        class ModelUploader;
        class ParticleMaterialCache;
        class VolumeProfile;
    }

    // UnusedAssetRelease::Update が、使わない物を捨てる先。
    struct UnusedAssetTargets
    {
        ModelLibrary& models;
        RenderPipeline::ModelUploader& uploader;
        // まだ作っていなければ nullptr。そのときは、材質と画像を捨てない。
        RenderPipeline::MaterialCache* materials = nullptr;
        RenderPipeline::ParticleMaterialCache* particle_materials = nullptr;
        // Volume が無いときに使う Profile。無ければ nullptr。
        const RenderPipeline::VolumeProfile* default_profile = nullptr;
    };

    // 重ねない切り替えのあとに、どのエンティティも使わないモデル、材質、画像を捨てる。
    //
    // 切り替えの回数（SceneManager::GetSwitchCount）が変わると、捨てる印を立てる。待っている LoadSceneAsync の
    // 依頼が無くなったフレームで捨てる。待っている依頼が使う物は、読み終わるまで分からないため。
    // 再生を止めたときと、切り替えに失敗したときは、回数が変わらないので捨てない。
    //
    // 使っている物は、今の Scene の全部のエンティティの参照（非アクティブ、無効の部品、切り替えで残した
    // エンティティを含む）と、このフレームの抽出の結果から集める。集め漏れた物は、次に引いたときに読み直される
    // （絵は変わらず、読む時間だけが増える）。
    class UnusedAssetRelease
    {
      public:
        // 描画の記録で、どの描画よりも前に、毎フレーム呼ぶ（捨てた SRV の番号を、このフレームの描画が引かない
        // ように）。FrameResources::BeginFrame と EndFrame のあいだに呼ぶ（残す材質を、ここで作ることがある）。
        // 捨てる処理をしたフレームは真（捨てる物が無くても真）。ほかのフレームは、ヒープを確保しない。
        bool Update(const Scene::SceneManager& manager, Scene::Scene& scene, const RenderExtractContext& extracted,
                    const UnusedAssetTargets& targets);

      private:
        // 材質と画像を捨てる。返す値は、捨てた画像の数。
        [[nodiscard]] uint32_t ReleaseMaterials(const std::vector<AssetRef>& references,
                                                const RenderExtractContext& extracted,
                                                const UnusedAssetTargets& targets);

        uint32_t switch_count = 0;
        bool is_release_pending = false;
        // 捨てるフレームで使い回す。
        std::vector<uint32_t> used_models;
        std::vector<AssetRef> used_materials;
        std::vector<AssetRef> lit_materials;
        std::vector<AssetRef> particle_materials;
        std::vector<RenderPipeline::MaterialTextureUse> used_textures;
    };
}

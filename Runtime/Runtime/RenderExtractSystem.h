#pragma once

#include <optional>
#include <vector>

#include "Core/Guid.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/ParticleShapeGizmoExtract.h"
#include "Runtime/UiTextCache.h"
#include "Runtime/VolumeInputBuilder.h"
#include "Scene/System.h"

namespace SDEngine::Asset
{
    class FontLibrary;
}

namespace SDEngine
{
    // RenderExtractSystem の入力と出力（Runtime.exe の中で 1 つ）。システムは自己登録で作られ、コンストラクタに引数を
    // 渡せないため、呼び出し側（main、テスト）はここに入力を置き、出力の scene を読む。
    // 触るのは、システムを動かすスレッド（メインスレッド）だけ。
    struct RenderExtractContext
    {
        // 出力。RenderExtractSystem が毎フレーム作り直す。ambient だけは呼び出し側が置く（環境光の設定が
        // ECS に入るまでの仮のもの）。
        RenderPipeline::RenderScene scene;
        // 入力。メッシュとマテリアルの参照（GUID と fileID）を引く。null のときは、メッシュは描かない。
        ModelLibrary* models = nullptr;
        // 入力。Volume の profile の値（Profile の GUID）から Profile を引く。空のときは、Profile 無しの Volume
        // になる。
        VolumeProfileResolver volume_profiles;
        // 入力。エディタで選んでいるエンティティの GUID（SetSelection と
        // --editor-overlay）。これらのメッシュに RenderMeshItem::selected
        // を付ける（選択アウトラインの対象）。
        std::vector<Guid> selection;
        // 入力。Text のフォントを引く。null のときは、文字を描かない。
        Asset::FontLibrary* fonts = nullptr;
        // Text の並びと大きさの控え。配置（UiContentLibrary）と抽出（UiExtractSystem）が、同じものを使う。
        // 入力を外すときに、呼び出し側が空にする（控えを、次のシーンやテストに残さないため）。
        UiTextCache text_cache;
        // 出力。UiExtractSystem が毎フレーム作り直す。描く側は、グラフの実行の終わりまで読む。
        RenderPipeline::UiDrawList ui;
    };

    [[nodiscard]] RenderExtractContext& GetRenderExtractContext();

    // ECS から RenderScene を作る。Presentation の段階で、停止中の編集も画面に出すので「常に」動く。
    //
    // 取り出すもの:
    //  - メッシュ: MeshFilter と MeshRenderer（有効）を持つ、アクティブなエンティティ。ワールド行列は LocalToWorld。
    //    メッシュとマテリアルの参照は ModelLibrary で引く。メッシュが引けないエンティティは描かない（警告は
    //    ModelLibrary が最初の 1 回だけ書く）。マテリアルが引けない（無参照を含む）プリミティブは、メッシュが持つ
    //    マテリアルを使う。
    //  - カメラ: 有効でアクティブな最初の Camera（Perspective として扱う。Orthographic は未対応）。
    //  - 光: 有効でアクティブな Light。
    //  - Volume: VolumeInputBuilder の出力（Layer、有効、ワールド行列を含む）。
    //  - 選択: メッシュのエンティティが RenderExtractContext::selection にあれば、RenderMeshItem::selected を立てる。
    //  - 選択: Volume のエンティティも、selection にあれば VolumeInput::selected を立てる。
    //  - ID バッファの番号: メッシュ、光、カメラ、Volume の entity_index に Entity::GetPickId を入れる。
    // コンテナは使い回し、定常状態ではヒープを確保しない（新しい参照が現れたフレームを除く）。
    class RenderExtractSystem final : public Scene::ISystem
    {
      public:
        void Update(Scene::SystemContext& context) override;

      private:
        // 前のフレームのワールド行列を、エンティティの GUID の順に並べたもの（モーションベクトル用）。
        // 毎フレームの確保を避けるため、2 本の vector を入れ替えて使い回す。
        struct EntityWorld
        {
            Guid entity;
            Matrix4x4 world;
            // Entity::GetPickId。1 つのフレームで閉じて読み直したシーンは、GUID が同じで、エンティティは別の物になる。
            // 作り直すと値が変わるので、GUID と両方が合うときだけ、前の行列を使う。
            uint32_t pick_id = 0;
        };

        VolumeInputBuilder volume_inputs;
        ParticleShapeGizmoExtract particle_shape_gizmos;
        std::vector<EntityWorld> previous_worlds;
        std::vector<EntityWorld> current_worlds;
        std::optional<RenderPipeline::Camera> previous_camera;
        // previous_camera を写したカメラのエンティティ。描くカメラが変わったら前のカメラを渡さない（TAA
        // の履歴を捨てる）。
        Guid previous_camera_entity{};
        uint32_t previous_camera_pick_id = 0;
        // 前に見た、重ねない切り替えの回数。変わったフレームで、前のフレームの値を捨てる。
        uint32_t switch_count = 0;
    };
}

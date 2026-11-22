# FR-TOON-05 スキニング（glTF の skin 変形）

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 のボーンのポーズ付け）、D-TOON-05、D-TOON-06、D-CNV-01、Q-TOON-07、Q-TOON-10、D-RND-01 のパス 0、FR-ECS-07（コンポーネントとシステムとして足す）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

(1) GPU の変形結果を読み戻して CPU 参照実装と一致する: 頂点位置の差 ≤ 1e-4 m（Q-TOON-07）。(2) ポーズを付けたモデルの画像テスト（D-TOON-06。D-TST-04 の画像テスト行）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Asset | `Asset/Vrm/VrmImporter.cpp`（足す） | — | glTF の skin（joints、inverseBindMatrices、JOINTS_0 / WEIGHTS_0）を読む。逆バインド行列にも Z の反転をかける（D-CNV-01）。影響ボーンは 1 頂点 4 つ（Q-TOON-10） |
| Scene | `Scene/Components/SkinnedMeshRenderer.h` | `SDEngine::Scene::SkinnedMeshRenderer` | スキンメッシュの参照と、ボーンのエンティティの並び（Unity と同じ名前。D-CNV-06） |
| Scene | `Scene/Vrm/VrmInstantiator.h/.cpp` | `SDEngine::Scene::InstantiateVrm()` | VRM を置いたときに、メッシュ（Skinned Mesh Renderer）とボーンをエンティティとして Hierarchy に並べる（§4 のボーンのポーズ付け） |
| Scene | `Scene/Systems/SkinningPoseSystem.h/.cpp` | `SDEngine::Scene::SkinningPoseSystem` | ボーンの Transform が変わったかを見て、変わったときだけボーン行列を作り、描画データに渡す（自己登録。FR-ECS-03） |
| RenderPipeline | `RenderPipeline/Skinning/SkinningPass.h/.cpp` | `SDEngine::RenderPipeline::SkinningPass` | パス 0（compute）。ポーズが変わったときだけ変形し、変形後の頂点バッファを全パスで使う（D-TOON-05） |
| RenderPipeline | `RenderPipeline/Skinning/SkinningReference.h/.cpp` | `SDEngine::RenderPipeline::SkinVerticesOnCpu()` | CPU 参照実装（テストで使う） |
| シェーダ | `Skinning.hlsl` | `CSMain` | 位置、法線、接線を 4 ボーンの重みで変形する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SkinningTests.cpp` | — | ポーズを付けて GPU で変形し、読み戻した位置を CPU 参照と比べる |
| テストシーン | `test_skinning_pose` | — | ポーズを付けたモデル（中身は確認したいこと 1） |

- シェーダのファイルの置き場所は、[FR-RHI-02](../01_画面クリアと三角形/FR-RHI-02.md) の確認したいこと 3 で決まる。
- スキニングしたメッシュの BLAS の更新は Surface Cache GI（FR-GI-06）で足す（D-TOON-08）。
- アニメーション中に毎フレーム変形するのは「アニメーション中のスキニング実行」（FR-ANIM-03）で足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) GPU と CPU の頂点位置の差 ≤ 1e-4 m | 同梱のモデルにいくつかのボーンの回転を与えて GPU で変形し、変形後の頂点バッファを読み戻して、CPU 参照実装の位置と全頂点で比べる（L1） | `Build/test-results.txt` の該当行と、最大の差 |
| (2) ポーズを付けたモデルの画像テスト | ヘッドレス実行（FR-TST-01）で `test_skinning_pose` を描き、候補と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）ポーズが変わったときだけ実行 | ポーズを変えないフレームで、パス 0 がカリングされるか実行されないことを、パスの実行の記録で確かめる（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- VRM 1.0 の読み込み（FR-TOON-01）、トゥーンの描画経路とアルファ（FR-TOON-03）
- 親子関係と Transform システム（FR-ECS-02）、システムの自己登録と毎フレーム実行（FR-ECS-03）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- Hierarchy のツリー表示と複数選択（FR-HIE-01）、モデルのドラッグ配置（FR-PLC-02）
- テストシーンの一覧（FR-TST-04）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`test_skinning_pose` のポーズ**（[40_検証](../../仕様書/品質/40_検証.md) で「作り始めるときに決める」とされている）。おすすめ: 同梱のモデルで、両腕を下ろし、片膝を曲げ、首を少し回したポーズ。肘と膝のように重みが混ざる所が画面に入るようにする。
2. **VRM をシーンに置いたときの保存の形。** ポーズの編集と保存（[FR-TOON-06](FR-TOON-06.md)）の確認したいこと 1 と同じ。

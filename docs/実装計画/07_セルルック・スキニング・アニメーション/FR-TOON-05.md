# FR-TOON-05 スキニング（glTF の skin 変形）

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 のボーンのポーズ付け）、D-TOON-05、D-TOON-06、D-TOON-10、D-ENG-59、D-CNV-01、D-CNV-09（GUID の表記）、Q-TOON-07、Q-TOON-10、D-RND-01 のパス 0、FR-ECS-07（コンポーネントとシステムとして足す）、D-ENG-52、D-TST-09、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

(1) GPU の変形結果を読み戻して CPU 参照実装と一致する: 頂点位置の差 ≤ 1e-4 m（Q-TOON-07）。(2) ポーズを付けたモデルの画像テスト（D-TOON-06。D-TST-04 の画像テスト行）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Asset | `Asset/Vrm/VrmImporter.cpp`（足す） | — | glTF の skin（joints、inverseBindMatrices、JOINTS_0 / WEIGHTS_0）を読む。逆バインド行列にも Z の反転をかける（D-CNV-01）。影響ボーンは 1 頂点 4 つ（Q-TOON-10） |
| Scene | `Scene/Components/SkinnedMeshRenderer.h` | `SDEngine::Scene::SkinnedMeshRenderer` | スキンメッシュの参照と、ボーンのエンティティの並び（Unity と同じ名前。D-CNV-06） |
| Scene | `Scene/Components/VrmNodeReference.h` | `SDEngine::Scene::VrmNodeReference` | VRM から作ったエンティティが持つ、VRM のアセットの GUID（D-CNV-09 の表記）と glTF のノードの番号 |
| Asset、EditorLink | ノード構成の問い合わせ（「モデルのドラッグ配置」FR-PLC-02 の `QueryNodeTree`。足す） | — | VRM のノード構成（メッシュ、ボーン、skin の joints）も返す |
| Editor.Core | モデルのドラッグ配置（FR-PLC-02。足す） | — | VRM を置いたときも、FR-PLC-02 と同じ道筋（ノード構成をランタイムに問い合わせ、GUID を振り、1 回の Undo で作る）で、エディタがメッシュ（Skinned Mesh Renderer）とボーンのエンティティを Hierarchy に並べ、`VrmNodeReference` を付ける（§4 のボーンのポーズ付け。D-TOON-10）。ボーンのエンティティはふつうのエンティティで、保存はシーンの保存と読み込み（FR-EDT-09）が Transform ごと全部書く |
| Scene | `Scene/Vrm/VrmSkinBinder.h/.cpp` | `SDEngine::Scene::BindVrmSkin()` | エディタから受け取ったエンティティの `VrmNodeReference` から、メッシュと skin を VRM のアセットに結び直すだけ。ランタイムはエンティティを作らず、シーンも書かない（D-TOON-10） |
| Scene | `Scene/Systems/SkinningPoseSystem.h/.cpp` | `SDEngine::Scene::SkinningPoseSystem` | ボーンの Transform が変わったかを見て、変わったときだけボーン行列を作り、描画データに渡す（自己登録。FR-ECS-03） |
| RenderPipeline | `RenderPipeline/Skinning/SkinningPass.h/.cpp` | `SDEngine::RenderPipeline::SkinningPass` | パス 0（compute）。ポーズが変わったときだけ変形し、変形後の頂点バッファを全パスで使う（D-TOON-05） |
| RenderPipeline | `RenderPipeline/Skinning/SkinningReference.h/.cpp` | `SDEngine::RenderPipeline::SkinVerticesOnCpu()` | CPU 参照実装（テストで使う） |
| シェーダ | `Runtime/Shaders/Skinning.hlsl` | `CSMain` | 位置、法線、接線を 4 ボーンの重みで変形する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SkinningTests.cpp` | — | ポーズを付けて GPU で変形し、読み戻した位置を CPU 参照と比べる（doctest の GPU のテスト。D-TST-11） |
| テストシーン | `Tests/Scenes/test_skinning_pose.scene`（D-ENG-59） | — | 同梱のモデルで、両腕を下ろし、片膝を曲げ、首を少し回したポーズ。肘と膝のように重みが混ざる所が画面に入るカメラ |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- Prefab は持たない（D-SCOPE-10）。VRM から作ったエンティティは、Unity の Prefab を展開した形に近い。
- スキニングしたメッシュの BLAS の更新は Surface Cache GI（FR-GI-06）で足す（D-TOON-08）。
- アニメーション中に毎フレーム変形するのは「アニメーション中のスキニング実行」（FR-ANIM-03）で足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) GPU と CPU の頂点位置の差 ≤ 1e-4 m | 同梱のモデルにいくつかのボーンの回転を与えて GPU で変形し、変形後の頂点バッファを読み戻して、CPU 参照実装の位置と全頂点で比べる（L1） | `Build/test-results.txt` の該当行と、最大の差 |
| (2) ポーズを付けたモデルの画像テスト | ヘッドレス実行（FR-TST-01）で `test_skinning_pose` を描き、候補（`Tests/Images/test_skinning_pose.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）ポーズが変わったときだけ実行 | ポーズを変えないフレームで、パス 0 がカリングされるか実行されないことを、パスの実行の記録で確かめる（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- VRM 1.0 の読み込み（FR-TOON-01）、トゥーンの描画経路とアルファ（FR-TOON-03）
- 親子関係と Transform システム（FR-ECS-02）、システムの自己登録と毎フレーム実行（FR-ECS-03）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- Hierarchy のツリー表示と複数選択（FR-HIE-01）、モデルのドラッグ配置（FR-PLC-02）、シーンの保存と読み込み（FR-EDT-09）
- テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_skinning_pose` は、同梱のモデルで、両腕を下ろし、片膝を曲げ、首を少し回したポーズ。肘と膝のように重みが混ざる所が画面に入るようにする。
2. VRM をシーンに置いたときの保存の形は、ポーズの編集と保存（[FR-TOON-06](FR-TOON-06.md)）の決めたこと 1 と同じ: VRM のアセットの GUID と glTF のノードの番号をボーンのエンティティに持たせ、ボーンのエンティティはふつうのエンティティとして Transform ごと全部書く。エンティティを作るのも、シーンに保存するのもエディタで、ランタイムはメッシュと skin を結び直すだけ（D-TOON-10）。

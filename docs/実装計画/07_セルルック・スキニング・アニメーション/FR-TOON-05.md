# FR-TOON-05 スキニング（glTF の skin 変形）

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 のボーンのポーズ付け）、D-TOON-05、D-TOON-06、D-TOON-10、D-ENG-59、D-CNV-01、D-CNV-09（GUID の表記）、Q-TOON-07、Q-TOON-10、D-RND-01 のパス 0、FR-ECS-07（コンポーネントとシステムとして足す）、D-ECS-06、D-ECS-07、D-ECS-09、D-ENG-37、D-ENG-52、D-TST-09、D-TST-11、[coding-style](../../rules/coding-style.md)、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は「親子関係と Transform システム」（FR-ECS-02）、「システムの自己登録と毎フレーム実行」（FR-ECS-03）、「ECS から RenderGraph への描画データ受け渡し」（FR-ECS-04）、「基本コンポーネントの Inspector 表示」（FR-INS-05）、「モデルのドラッグ配置」（FR-PLC-02）、「Project のドラッグ＆ドロップ」（FR-PRJ-02）に合わせた。

### 受け入れ条件（仕様書のまま）

(1) GPU の変形結果を読み戻して CPU 参照実装と一致する: 頂点位置の差 ≤ 1e-4 m（Q-TOON-07）。(2) ポーズを付けたモデルの画像テスト（D-TOON-06。D-TST-04 の画像テスト行）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Asset | `Asset/Vrm/VrmImporter.cpp`、`Asset/ModelData.h`（足す） | `SDEngine::Asset::SkinData` | glTF の skin（`joints` のノードの番号、`inverseBindMatrices`）と、頂点の `JOINTS_0` / `WEIGHTS_0` を読む。逆バインド行列にも Z の反転をかける（D-CNV-01。`S · M · S`、S = diag(1, 1, −1, 1)）。影響ボーンは 1 頂点 4 つ（Q-TOON-10）。重みの和が 1 でない頂点は、和で割って 1 にする |
| Asset | `Asset/ModelData.h/.cpp`（足す） | `GetNodeHierarchy()` | ノード構成に、ノードごとの skin の番号（メッシュを持つノード）と、skin ごとの joints を足す |
| Scene | `Scene/SkinnedMeshRenderer.h` | `SDEngine::Scene::SkinnedMeshRenderer` | `enabled`、`mesh`（メッシュのサブアセットの参照 `{guid, fileID}`）、`materials`、`bones`（ボーンのエンティティ参照の並び。skin の joints と同じ順）、`root_bone`。名前は Unity と同じ（D-CNV-06）。`SDENGINE_COMPONENT` で登録する（FR-ECS-05）。Add Component の一覧（S-03）に `Skinned Mesh Renderer` として出る |
| Scene | `Scene/VrmNodeReference.h` | `SDEngine::Scene::VrmNodeReference` | VRM から作ったエンティティが持つ、VRM のアセットの GUID（D-CNV-09 の表記）と glTF のノードの番号。型情報に登録し、保存する |
| Scene | `Scene/SkinBinding.h` | `SDEngine::Scene::SkinBinding` | ランタイム専用（Q-ECS-02。`runtimeOnly`）。結び直した skin（逆バインド行列の並びへの参照と、ボーンのエンティティのハンドル）と、今のボーン行列の並び、ポーズの版の番号 |
| Scene | `Scene/Vrm/VrmSkinBinder.h/.cpp` | `SDEngine::Scene::BindVrmSkin()` | エディタから受け取ったエンティティの `VrmNodeReference` と `SkinnedMeshRenderer` から、メッシュと skin を VRM のアセットに結び直し、`SkinBinding` を付ける。ランタイムはエンティティを作らず、シーンも書かない（D-TOON-10）。読み込んだ VRM は GUID ごとに 1 回だけ読む |
| Scene | `Scene/SkinningPoseSystem.h/.cpp` | `SDEngine::Scene::SkinningPoseSystem` | Presentation の段階で、描画データの取り出し（`RenderExtractSystem`）の前に動く（D-ECS-06、D-ECS-07）。動く時の区別は「常に」（D-ECS-09。停止中のポーズの編集も画面に出す）。ボーンの `LocalToWorld` が前のフレームと変わったときだけ、ボーン行列 `逆バインド行列 × ボーンのワールド行列 × メッシュのワールド行列の逆`（行ベクトル。02_規約）を作り、ポーズの版の番号を 1 つ進める。毎フレームの確保をしない（D-ENG-37） |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp`（足す） | — | `SkinnedMeshRenderer` と `SkinBinding` を、`RenderScene` のスキンメッシュの描画項目（ボーン行列とポーズの版の番号）にする |
| RenderPipeline | `RenderPipeline/RenderScene.h`（足す） | `SkinnedDrawItem` | スキンメッシュの描画項目 |
| RenderPipeline | `RenderPipeline/Skinning/SkinnedMeshInstance.h/.cpp` | `SDEngine::RenderPipeline::SkinnedMeshInstance` | スキンメッシュ 1 つの、変形後の頂点バッファ（位置、法線、接線）とボーン行列のバッファ。最後に変形したポーズの版の番号を持つ。破棄は、使っていたフレームの GPU の完了のあと（D-ENG-53） |
| RenderPipeline | `RenderPipeline/Skinning/SkinningPass.h/.cpp` | `SDEngine::RenderPipeline::SkinningPass` | パス 0（compute）。`DeferredRenderer` がほかのパスより前に登録する。ポーズの版の番号が `SkinnedMeshInstance` の値と違う項目だけを変形する。変形する項目が無いフレームはパスを登録しない。変形後の頂点バッファは、Depth Prepass、Toon Forward、アウトライン、影など全パスで使う（D-TOON-05） |
| RenderPipeline | `RenderPipeline/Skinning/SkinningReference.h/.cpp` | `SDEngine::RenderPipeline::SkinVerticesOnCpu()` | CPU 参照実装（double）。テストで使う |
| シェーダ | `Runtime/Shaders/Skinning.hlsl` | `CSMain` | 位置、法線、接線を 4 ボーンの重みで変形する。法線と接線は行列の 3×3 で変形して正規化する |
| EditorLink | `QueryNodeTree` の受け口（FR-PLC-02。足す） | — | 応答に、メッシュを持つノードの skin の番号と、skin ごとの joints を足す |
| Editor.Core | `Placement/ModelDropPlacer.cs`、`Hierarchy/HierarchyDropHandler.cs`（FR-PLC-02、FR-PRJ-02。足す） | — | ノード構成に skin があれば、そのメッシュのエンティティに Mesh Renderer ではなく Skinned Mesh Renderer を付け、`bones` に joints のノードから作ったエンティティを並べる。VRM から作った全エンティティに `VrmNodeReference` を付ける。GUID の発番と 1 回の Undo は FR-PLC-02 と同じ（D-TOON-10）。ボーンのエンティティはふつうのエンティティで、保存はシーンの保存と読み込み（FR-EDT-09）が Transform ごと全部書く |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SkinningTests.cpp`、`Tests/Runtime.Tests/Scene/SkinningPoseSystemTests.cpp`、`Tests/Runtime.Tests/Asset/VrmSkinImportTests.cpp` | — | 下のテストコード |
| テスト | `Tests/Editor.Tests/Placement/VrmPlacementTests.cs` | — | ノード構成を返す偽物で、skin のあるモデルを置くと Skinned Mesh Renderer とボーンと `VrmNodeReference` ができ、1 回の Undo で消える |
| テストシーン | `Tests/Scenes/test_skinning_pose.scene`（D-ENG-59） | — | 同梱のモデルで、両腕を下ろし、片膝を曲げ、首を少し回したポーズ。肘と膝のように重みが混ざる所が画面に入るカメラ（決めたことの 1）。シーンの YAML（02_規約 §3.4）を直接書いて作り、ボーンのエンティティの Transform に回転を書く（D-TST-15）。読み込みのテストで開けることを確かめて Git に入れる |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- Prefab は持たない（D-SCOPE-10）。VRM から作ったエンティティは、Unity の Prefab を展開した形に近い。
- FR-TOON-02〜04 で Mesh Renderer として置いていた `test_toon` などのシーンは、この要件で置き直す（T ポーズのまま。絵は変わらない）。アウトラインの幅モードごとの 6 つのシーン（FR-TOON-04）は手で直さず、置き直した `test_toon_upper_body.scene` と `test_toon_full_body.scene` から `Tools/Make-ToonOutlineVariants.ps1 -WriteScenes` で作り直す（決めたこと 4）。
- スキニングしたメッシュの BLAS の更新は Surface Cache GI（FR-GI-06）で足す（D-TOON-08）。
- アニメーション中に毎フレーム変形するのは「アニメーション中のスキニング実行」（FR-ANIM-03）で足す。

### 手順

1. `SkinData` の読み込みと、そのテスト（下の 1）を作る。
2. `SkinVerticesOnCpu()` と `Skinning.hlsl` と `SkinningPass` を作り、テスト 2（受け入れ条件 (1)）を通す。ECS を通さず、テストの中でボーン行列を作って渡す。
3. `SkinnedMeshRenderer`、`VrmNodeReference`、`SkinBinding` を登録し、`BindVrmSkin()` と `SkinningPoseSystem` を作る。テスト 3、4 を通す。型情報の列挙と実行順の一覧に出ることも確かめる（FR-ECS-07 の決めたことの 1）。
4. `RenderExtractSystem` と `DeferredRenderer` にスキンメッシュを足し、全パスが変形後の頂点バッファを使うようにする。
5. `QueryNodeTree` の応答と、エディタの配置に skin を足す。`VrmPlacementTests` を通す。
6. `test_skinning_pose.scene` を YAML を直接書いて作り（D-TST-15）、ヘッドレス実行で描いて候補を作る（承認待ち）。`test_toon` などを置き直し、候補との差が 0 であることを確かめる。
7. `RunTests.bat` を回す。

### テストコード

```cpp
// Asset/VrmSkinImportTests.cpp（L1）
TEST_CASE("inverse bind matrices are converted with the same Z flip as the vertices")  // D-CNV-01
{
    // 同梱のモデルで、バインドポーズ（ボーンのワールド行列 = 逆バインド行列の逆）で CPU 変形した頂点が、
    // 変形しない頂点と 1e-5 m 以内で一致する（Z の反転が頂点と逆バインド行列で揃っていれば一致する）
}

// RenderPipeline/SkinningTests.cpp（受け入れ条件 (1)。doctest の GPU のテスト。D-TST-11）
TEST_CASE("GPU skinning matches the CPU reference within 1e-4 m for every vertex")
{
    const auto vrm = SDEngine::Asset::ImportVrm(AssetsPath("Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm"));
    REQUIRE(vrm.has_value());
    // 左右の上腕、左の下腿、首を既知の角度で回したポーズを、テストの中でノードの木から計算してボーン行列にする
    const auto bone_matrices = ComputeBoneMatrices(*vrm, TestPose());
    const auto gpu = RunSkinningOnGpu(**device, *vrm, bone_matrices);  // SkinningPass で変形し、読み戻す
    const auto cpu = SDEngine::RenderPipeline::SkinVerticesOnCpu(*vrm, bone_matrices);
    double max_error = 0.0;
    for (size_t index = 0; index < cpu.size(); ++index)
    {
        max_error = std::max(max_error, Distance(gpu[index].position, cpu[index].position));
    }
    MESSAGE("max position error (m): " << max_error);
    CHECK(max_error <= SDEngine::Tests::GetTolerance("skinning_position"));  // 1e-4 m（Q-TOON-07）
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// Scene/SkinningPoseSystemTests.cpp（L1）
TEST_CASE("bone matrices are rebuilt only when a bone transform changes")
{
    // 1 フレーム目で版の番号が 1。何も変えずに回すと 1 のまま。ボーンを 1 つ回すと 2
}

TEST_CASE("BindVrmSkin links entities with VrmNodeReference to the VRM skin")  // D-TOON-10
{
    // エディタが作るのと同じエンティティ（Skinned Mesh Renderer とボーンと VrmNodeReference）をテストの中で作り、
    // BindVrmSkin のあとに SkinBinding の joints の数とボーンのハンドルが skin の joints と一致する
}
```

```csharp
// Tests/Editor.Tests/Placement/VrmPlacementTests.cs
[Fact]
public void Dropping_a_skinned_model_creates_bones_and_a_skinned_mesh_renderer_in_one_undo()
{
    // ノード構成の偽物: Root - Hips - Spine と、skin 0（joints: Hips, Spine）を持つ Body のメッシュ
    // 置いたあと、Body に SkinnedMeshRenderer（bones = [Hips, Spine] の GUID）、全エンティティに VrmNodeReference。
    // Undo 1 回で全部消え、Redo で同じ GUID で戻る
}
```

- 許容値 `skinning_position`（1e-4 m）を `Tests/tolerances.json` に足す（FR-TST-05）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) GPU と CPU の頂点位置の差 ≤ 1e-4 m | テストコードの `SkinningTests`。同梱のモデルにいくつかのボーンの回転を与えて GPU で変形し、変形後の頂点バッファを読み戻して、CPU 参照実装の位置と全頂点で比べる（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行と、`Build/test-log.txt` の最大の差 |
| (2) ポーズを付けたモデルの画像テスト | ヘッドレス実行（FR-TST-01）で `test_skinning_pose` を描き、候補（`Tests/Images/test_skinning_pose.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| （補助）ポーズが変わったときだけ実行 | `SkinningPoseSystemTests`（L1）と、ポーズを変えないフレームで RenderGraph にパス 0 が登録されないことを確かめるテスト（L1） | `Build/test-results.txt` の該当行 |
| （補助）エディタが作る | `VrmPlacementTests`（L1） | `Build/test-results.txt` の「L1 C# unit tests (xUnit)」の行 |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11。`Runtime.exe --count-allocations` で `test_skinning_pose` を回す） | `Build/test-log.txt`、`Build/test-results.txt` |

### 先に要るもの

- VRM 1.0 の読み込み（FR-TOON-01）、トゥーンの描画経路とアルファ（FR-TOON-03）
- 親子関係と Transform システム（FR-ECS-02）、システムの自己登録と毎フレーム実行（FR-ECS-03）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- Hierarchy のツリー表示と複数選択（FR-HIE-01）、モデルのドラッグ配置（FR-PLC-02）、シーンの保存と読み込み（FR-EDT-09）
- テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- 同梱のモデルで、重みの和が 1 でない頂点があるか（あれば数をログに書く）。
- `test_skinning_pose` の具体の角度（両腕、片膝、首）は、肘と膝の重みが混ざる所が画面に入る値を選び、シーンのファイルに残る値をそのまま記録とする。
- ボーンの `LocalToWorld` が変わったかの判定を、行列の比較で行うか、Transform の変更の印で行うか。毎フレームの確保をせず、全ボーンの比較が重すぎないこと（ボーンの数は同梱のモデルで数える）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_skinning_pose` は、同梱のモデルで、両腕を下ろし、片膝を曲げ、首を少し回したポーズ。肘と膝のように重みが混ざる所が画面に入るようにする。
2. VRM をシーンに置いたときの保存の形は、ポーズの編集と保存（[FR-TOON-06](FR-TOON-06.md)）の決めたこと 1 と同じ: VRM のアセットの GUID と glTF のノードの番号をボーンのエンティティに持たせ、ボーンのエンティティはふつうのエンティティとして Transform ごと全部書く。エンティティを作るのも、シーンに保存するのもエディタで、ランタイムはメッシュと skin を結び直すだけ（D-TOON-10）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: コンポーネントのファイルは `Scene/` の直下に置く（`Scene/SkinnedMeshRenderer.h`、`Scene/VrmNodeReference.h`、`Scene/SkinBinding.h`）。詳細の 03 と、今のコード（`Runtime/Scene/` は直下だけ）と、06 の作業の計画（`Scene/Light.h`、`Scene/Camera.h`）がこの形にそろっている。08 の作業の計画に残る `Scene/Components/` は、08 の確認したいことを片付けるときに直下へ直す。理由: 既にあるコードとそろい、フォルダを分けたくなったときもインクルードの経路を一括で置き換えるだけで済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

4. `test_toon` などのシーンの置き直しは、シーンの YAML（02_規約 §3.4）を直接書いて行う（D-TST-15）。メッシュのエンティティを Skinned Mesh Renderer に替え、ボーンのエンティティと `VrmNodeReference` を足す（エディタの配置（`ModelDropPlacer`）と同じ形）。アウトラインの幅モードごとの 6 つのシーン（FR-TOON-04）は、置き直した `test_toon_upper_body.scene` と `test_toon_full_body.scene` から、FR-TOON-04 の決めたこと 6 のとおり `Make-ToonOutlineVariants.ps1 -WriteScenes` で作り直す（モデルの GUID の置き換えは `VrmNodeReference` の GUID にも当たる）。置き直したすべてのシーンで、候補との差が 0 であることを確かめる（D-TST-12 の (1)）。理由: 6 つのシーンを元の 2 つから作るので、置き直しの手間と食い違いが 2 つのシーンの分だけになる。

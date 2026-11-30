# FR-INS-09 Render Pipeline Asset の Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、§4 の S-10 とその注）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Default Profile の置き場所と中身）、[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注（Toon: Receive SSAO / SSR）、[26_Project](../../仕様書/エディタ/26_Project.md) §3.5（アセットの本体の形式、`.meta`）、D-RG-05、D-ENG-52（Render Pipeline Asset は `Assets/Settings/`）、D-ENG-59、D-ENG-60（Render Pipeline Asset のファイルと読み込みの向き）、D-ENG-61（YAML の値の書き方、114 の最上位の鍵）、D-ENG-62（enum の整数）、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は 03 の作業の計画（`VolumeManager` の Default Profile、`VolumeProfileSerializer`、`MetaFile`、`AssetReferenceFieldViewModel`、`UndoStack`）と FR-RND-04 の `ShadowSettings` に合わせた。

### 受け入れ条件（仕様書のまま）

UI 自動化（FlaUI）: S-10 の要素が、この仕様書の S-10 の図（02 の S-10 に、Default Volume Profile と Toon: Receive SSAO / SSR と HDR Output を足したもの）の並びと名前で存在する（画素は判定しない）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Asset | `Asset/RenderPipelineAssetDesc.h` | `SDEngine::Asset::RenderPipelineAssetDesc` | S-10 の項目の CPU のデータ: Rendering Path（Deferred だけの enum）、Depth Priming、HDR、Render Scale、Max Distance、Cascade Count、Resolution、Grading Mode、LUT Size、Default Volume Profile（`{guid, fileID}`）、Toon: Receive SSAO、Toon: Receive SSR（既定 false）、Renderer Features の一覧。既定値は S-10 の図の値 |
| Asset | `Asset/RenderPipelineAssetLoader.h/.cpp` | `SDEngine::Asset::LoadRenderPipelineAsset(std::string_view yaml)`、`LoadRenderPipelineAssetFile(path)` | `.renderpipeline`（主のオブジェクトは `--- !u!114 &11400000`、最上位の鍵は `MonoBehaviour:`、型名を `m_TypeName` に持ち、項目は S-10 の並び。値は bool が 0 / 1、enum が整数。D-ENG-59、D-ENG-60、D-ENG-61、D-ENG-62）を rapidyaml で読み、`Result<RenderPipelineAssetDesc>` を返す。Default Volume Profile は `{fileID: 11400000, guid: <GUID>, type: 2}` で指す（D-ENG-61 (4)）。Asset は Core だけを参照する |
| RenderPipeline | `RenderPipeline/RenderPipelineAsset.h/.cpp` | `SDEngine::RenderPipeline::RenderPipelineAsset` | `RenderPipelineAssetDesc` を受け取り（D-ENG-60）、ランタイムで持つ。動きにつなぐのは Shadows（`GetShadowSettings()` が FR-RND-04 の `ShadowSettings` を返す）と Default Volume Profile（Volume のコア（FR-VOL-01）の `VolumeManager` に渡す）だけ。ほかの項目は値を持つだけ |
| Runtime.exe | `Runtime/Runtime/App/SceneSource.cpp`（`main.cpp` は分けた。D-PH-53。`Asset::SelectRenderPipelineAssetFile` で選ぶ） | — | 起動時に `Assets/Settings/` の `.renderpipeline` を 1 つ読む。無ければ既定値（`RenderPipelineAssetDesc{}`）を使い、ログに書く（ランタイムはファイルを書かない。決めたこと 1 の「無ければ既定値で作る」は、ランタイムでは既定値を使うと読む）。2 つ以上あるときは、ファイル名の順で最初の 1 つを使って警告をログに書く（決めたこと 5） |
| RenderPipeline | `RenderPipeline/DeferredRenderer.h/.cpp`（変える。D-PH-63 の残り） | `SetDefaultVolumeProfileProvider(std::function<const VolumeProfile*()>)` | Volume のブレンド（`scene_volume_manager.Update` の前）で、受け取った関数が返す Profile を `scene_volume_manager.SetDefaultProfile` に渡す（関数が無いか nullptr なら Default 無し）。`DeferredRenderer.h` の「Default Profile は、ここには届いていない」の注を消す。RenderPipeline は Scene を参照しないので、関数だけを受け取る（[cpp-runtime](../../rules/cpp-runtime.md)） |
| Runtime.exe | `Runtime/Runtime/App/FrameRecord.cpp`（`CreateSceneRenderer`）、`Runtime/Runtime/TestScenes.cpp`（変える。D-PH-63 の残り） | — | renderer を作ったあと、`default_profile_provider` を渡す。中身は `App/DebugTools.cpp` の `SetVolumeDebugPanelSource` に渡す関数と同じ（`SceneSource::default_volume_profile` を返す）。`TestScenes.cpp` は、読んだ `volume_profile`（`volume_manager.SetDefaultProfile` に渡しているもの）を返す関数を渡す |
| Editor.Core | `Assets/RenderPipelineAssetDocument.cs`、`Assets/RenderPipelineAssetSerializer.cs` | `RenderPipelineAssetDocument`、`RenderPipelineAssetSerializer` | メモリ上の Render Pipeline Asset と、`.renderpipeline` の YAML の読み書き（VYaml。D-ENG-59）。知らない項目は保持して書き戻す。編集で未保存マークを付け、`DirtyAssetTracker`（FR-VOL-02）に載る。保存は保存の操作のとき（§3.4 と同じ） |
| Editor.Core | `Assets/RenderPipelineAssetLocator.cs` | `RenderPipelineAssetLocator` | エディタも `Assets/Settings/` の 1 つ（`.renderpipeline`）を使う。無ければ既定値で書く（Unity と同じ YAML。`.meta` は `NativeFormatImporter`、`mainObjectFileID: 11400000`。D-ENG-59） |
| Editor.Core | `Inspector/RenderPipeline/RenderPipelineAssetInspectorViewModel.cs` | `SDEngine.Editor.Core.Inspector.RenderPipeline.RenderPipelineAssetInspectorViewModel` | S-10 の項目を、Rendering、Quality、Shadows、Post-processing、Volumes、Toon、Renderer Features の折りたたみの見出しの順に並べる。Default Volume Profile はアセット参照のフィールド（FR-INS-07。`assetType` は VolumeProfile）。値の変更はコマンドにして Undo に積む（FR-EDT-08）。ランタイムへの送り方は Material と同じ `DocPatch` と `DocSet`（決めたこと 4） |
| Editor | `Inspector/RenderPipeline/RenderPipelineAssetInspectorView.xaml` | — | S-10 の並びの画面。AutomationId は `Inspector.RenderPipelineAsset.<項目名>` |
| EditorLink | `Runtime/EditorLink/` のメッセージの適用（足す） | — | 変更を受けて `RenderPipelineAsset` を更新する（D-ENG-52） |
| テストデータ | `Tests/Data/RenderPipeline/known.renderpipeline`、`.meta` | — | 既知の値（既定と違う値）のファイル。C++ と C# で共有する（D-TST-09） |
| テスト | `Tests/Runtime.Tests/Asset/RenderPipelineAssetLoaderTests.cpp` | — | `known.renderpipeline` を読んだ値がファイルに書いた値と一致すること、Toon の 2 つの bool の既定値が false であること、既定値が S-10 の値であること |
| テスト | `Tests/Runtime.Tests/RenderPipeline/RenderPipelineAssetTests.cpp` | — | `GetShadowSettings()` がファイルの Shadows の値を返すこと、Default Volume Profile が `VolumeManager` に渡ること |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DeferredDefaultProfileTests.cpp`（D-PH-63 の残り） | — | GPU のテスト（`DeferredTestFixture`）。Volume が無く `uniform_environment` でないシーンで、Aerial Perspective を Enabled にした Default Profile を `SetDefaultVolumeProfileProvider` で渡して `Render` すると、グラフに `AerialPerspectiveLut` のパスが入る。関数が nullptr を返すと入らない |
| テスト | `Tests/Editor.Tests/Assets/RenderPipelineAssetSerializerTests.cs` | — | 往復の完全一致。C++ と同じ `known.renderpipeline` を読んで同じ値になること。ファイルが無いときに既定値で書くこと |
| テスト | `Tests/Editor.Tests/Inspector/RenderPipelineAssetInspectorViewModelTests.cs` | — | 項目の並び、値の変更で Undo に 1 つ積まれ、Undo で戻ること |
| テスト | `Tests/Editor.UiTests/Inspector/RenderPipelineAssetInspectorUiTests.cs` | — | 受け入れ条件。S-10 の要素のうち、この要件で今ある要素の並びと名前を FlaUI で確かめる（L2） |

- この要件で今ある S-10 の要素: Rendering（Rendering Path、Depth Priming）、Quality（HDR、Render Scale）、Shadows（Max Distance、Cascade Count、Resolution）、Post-processing（Grading Mode、LUT Size）、Volumes（Default Volume Profile）、Toon（Toon: Receive SSAO、Toon: Receive SSR）、Renderer Features（一覧と Add Renderer Feature）。
- あとの要件で足す要素（§4 の S-10 の注）: HDR Output は「AgX・HDR 出力」（FR-PP-07）、Upscaler Priority は「アップスケーラの選択」（FR-RND-08。D-RND-08）、Renderer Features の「Toon (MToon)」と「Surface Cache GI」は、それぞれ「セルルック、スキニング、アニメーション」と「Surface Cache GI」。足す要件で、UI 自動化のテストの期待にも足す（決めたこと 3）。受け入れ条件の「HDR Output を足したもの」の照らし合わせは、FR-PP-07 で行う（FR-PP-07 の動作検証の表の UI 自動化の行。FR-PP-07 の決めたこと 3）。
- Rendering Path、Depth Priming、HDR、Render Scale、Grading Mode、LUT Size は、値を持って保存し、画面に出すまで。動きにつなぐのは、それぞれの機能を作るとき。
- 「Toon: Receive SSAO / SSR」の判定は「GTAO と SSR」（FR-RND-07）で行う。この要件では値を持ち、保存して、画面に出すまで。

### 手順

1. `RenderPipelineAssetDesc` と `LoadRenderPipelineAsset` を作る。テストを先に書く（下の 1）。`known.renderpipeline` を置く。
2. `RenderPipelineAsset` を作り、`ShadowSettings`（FR-RND-04）と `VolumeManager` の Default Profile（FR-VOL-01）につなぐ。Runtime.exe の起動で読む。テストを先に書く（下の 2）。
3. C# の `RenderPipelineAssetDocument`、`RenderPipelineAssetSerializer`、`RenderPipelineAssetLocator` を作る。往復のテストを先に書く（下の 3）。
4. `RenderPipelineAssetInspectorViewModel` と画面を作る。テストを先に書く（下の 4）。
5. ランタイムへの送り方（決めたこと 4）と EditorLink の適用を足す。
6. UI テストを書く（下の 5）。
7. D-PH-63 の残り（13 の前に作る）: `DeferredRenderer::SetDefaultVolumeProfileProvider` を作り、`FrameRecord.cpp` と `TestScenes.cpp` から `default_profile_provider` を渡す。テストを先に書く（`DeferredDefaultProfileTests`）。Game View の後処理（`App/GameViewRecord.cpp` の `SetDefaultProfile`）と Volume のデバッグパネル（`App/DebugTools.cpp`）は、すでに Default Profile を渡しているので変えない。流れは実装、動作検証、レビューの順（D-PH-40、D-PH-61）。

### テストコード

```cpp
// Tests/Runtime.Tests/Asset/RenderPipelineAssetLoaderTests.cpp
TEST_CASE("render pipeline asset defaults match S-10")
{
    const SDEngine::Asset::RenderPipelineAssetDesc desc;
    CHECK(desc.shadow_max_distance == 150.0f);
    CHECK(desc.shadow_cascade_count == 4);
    CHECK(desc.shadow_resolution == 2048);
    CHECK_FALSE(desc.toon_receive_ssao);
    CHECK_FALSE(desc.toon_receive_ssr);
}

TEST_CASE("LoadRenderPipelineAsset reads the values written in the file")
{
    const auto desc = SDEngine::Asset::LoadRenderPipelineAssetFile(TestDataPath("RenderPipeline/known.renderpipeline"));
    REQUIRE(desc.has_value());
    CHECK(desc->shadow_max_distance == 80.0f);
    CHECK(desc->toon_receive_ssao);
    CHECK(desc->default_volume_profile.guid == KNOWN_PROFILE_GUID);
}

// Tests/Runtime.Tests/RenderPipeline/RenderPipelineAssetTests.cpp
TEST_CASE("shadow settings come from the render pipeline asset")
{
    const SDEngine::RenderPipeline::RenderPipelineAsset asset(MakeDesc({.shadow_cascade_count = 2}));
    CHECK(asset.GetShadowSettings().cascade_count == 2);
}
```

```csharp
// Tests/Editor.Tests/Assets/RenderPipelineAssetSerializerTests.cs
[Fact]
public void Known_file_round_trips_and_matches_the_runtime_values()
{
    var yaml = RepoFile.Read("Tests/Data/RenderPipeline/known.renderpipeline");
    var asset = RenderPipelineAssetSerializer.Read(yaml);
    Assert.Equal(80f, asset.ShadowMaxDistance);  // C++ の LoadRenderPipelineAsset と同じ期待
    Assert.Equal(yaml, RenderPipelineAssetSerializer.Write(asset));
}

// Tests/Editor.Tests/Inspector/RenderPipelineAssetInspectorViewModelTests.cs
[Fact]
public void Changing_cascade_count_pushes_one_undo()
{
    // Cascade Count を 4 → 2。UndoStack に 1 つ積まれ、未保存。Undo で 4 に戻る
}

// Tests/Editor.UiTests/Inspector/RenderPipelineAssetInspectorUiTests.cs（受け入れ条件）
[UiFact]
public void S10_elements_present_now_exist_in_order_with_their_names()
{
    // Assets/Settings/ の Render Pipeline Asset を選んで起動し、上の「この要件で今ある S-10 の要素」の並びと名前を照らし合わせる
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| S-10 の要素が並びと名前で存在する | `RenderPipelineAssetInspectorUiTests`（FlaUI。L2）。`Assets/Settings/` の Render Pipeline Asset を選び、今ある S-10 の要素の名前と並びを順に照らし合わせる（あとの要件で足す 4 つの要素は、足すときに期待に入れる）。画素は比べない。デスクトップが無ければ理由付きの SKIP | `Build/test-results.txt` の UI 自動化の行 |
| （補助）既定値と往復 | `RenderPipelineAssetLoaderTests`、`RenderPipelineAssetTests`（L1）、`RenderPipelineAssetSerializerTests`、`RenderPipelineAssetInspectorViewModelTests`（L1） | `Build/test-results.txt` の該当行 |
| （補助）Default Profile が renderer の Volume のブレンドに届く（D-PH-63 の残り） | `DeferredDefaultProfileTests`（L1。`-tc` で絞って Debug で回す。D-PH-50）。既存の `RenderPipelineAssetTests`、`VolumeDebugPanelTests` も同じく通ること。Default Profile を使うテストのシーンの画像が変わるときは、golden を書き換えずに報告する | doctest の結果 |
| （補助）影の値の受け取り | `test_shadows`（FR-RND-04）の画像が、既定値の Render Pipeline Asset で変わらないこと（候補のまま PASS） | `Build/test-results.txt` の L2 の行 |

### 先に要るもの

- 影（CSM・シャドウアトラス）（FR-RND-04。Shadows の値の受け取り先）
- Volume のコア（FR-VOL-01。Default Profile）、Volume Profile の保存と読み込み（FR-VOL-02 の `DirtyAssetTracker`）
- 型情報からの自動表示（FR-INS-03）、アセット参照フィールドの割り当て（FR-INS-07）、GUID と .meta（FR-PRJ-05）
- 全編集操作の Undo / Redo（FR-EDT-08）

### 実装で確かめること

- 各項目の YAML の名前（D-ENG-59 (C) の「型情報の名前に `m_` を付け、先頭を大文字にする」で作る。URP の UniversalRenderPipelineAsset のシリアライズ名（`m_ShadowDistance` など）とは同じにならない項目があるので、どちらに合わせるかを D-ENG-59 (C) の決まりで確かめる）。
- UI テストで `Assets/Settings/` の Render Pipeline Asset を選ぶ手段（FR-INS-08 の「実装で確かめること」と同じ。Project で選ぶか、起動の引数か）。
- Default Volume Profile が空（None）のときの `VolumeManager` の動き（FR-VOL-01 の Default Profile の扱いのまま動くか）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 使う Render Pipeline Asset は、`Assets/Settings/` に 1 つだけ置き（D-ENG-52）、エディタとランタイムはそれを使う。無ければ既定値で作る。
2. S-10 のすべての項目を持って保存し、画面に出す。動きにつなぐのは Shadows と Default Volume Profile だけにし、残りはそれぞれの機能を作るときにつなぐ。Rendering Path の選択肢は Deferred だけ。
3. UI 自動化は、この要件で今ある要素だけを照らし合わせ、足す要件のときにテストの期待に足す。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: Render Pipeline Asset も Material と同じドキュメントとして扱う。全体送りでは `SyncDoc` に入れ、編集は `DocPatch`、丸ごとの置き換えは `DocSet` で送る（FR-INS-08 の決めたこと 3。`kind` は RenderPipelineAsset）。シーンから参照されないので、digest（21_通信と同期 §3.4）の対象には足さない。理由: 本体が YAML のアセット（`type: 2`。D-ENG-61 (4)）の 1 つなので、同じ仕組みに乗せれば送り方を新しく作らずに済む。
5. 自己解決（D-PH-31）: `Assets/Settings/` に `.renderpipeline` が 2 つ以上あるときは止めずに、ファイル名の序数順（大文字と小文字を区別しない順。C++ と C# で同じ比べ方）で最初の 1 つを使い、警告をログに書く（エディタは Console にも出す）。選ぶ規則は、Runtime.exe と `RenderPipelineAssetLocator` のそれぞれ 1 つの関数に置く。理由: 起動を止めずに済み、あとで使うものを選ぶ欄を足すときも、選ぶ関数を替えるだけで済む。
6. 自己解決（D-PH-31）: 既定のファイル名は S-10 の図の名前の `Assets/Settings/DefaultPipeline.renderpipeline`。Default Volume Profile は、同じフォルダの `DefaultVolumeProfile.volumeprofile`（S-10 の図の名前）を指し、無ければエディタが Render Pipeline Asset と一緒に作る。中身は 13_Volume §3.2 のとおり Exposure と Tonemapping（PBR Neutral）だけにするが、その 2 つのオーバーライド（FR-PP-03、FR-PP-01）ができるまでは空の Profile にし、できた要件で既定の中身に足す。理由: 図と同じ名前で先に作っておけば、中身を足すときに指し先を変えずに済む。

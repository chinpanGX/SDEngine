# FR-GV-01 Game View

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2、§3.4、S-12、D-EDT-06、D-ENG-08、Q-VP-04、Q-VP-05）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4（MainCamera の Tag）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（VolumeStack はカメラごと）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)（ビューのメッセージ）、D-ENG-52、D-EDT-09、D-TST-04、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は 03 の作業の計画（`ViewHost`、`ViewAttach` / `ViewResize`、`SceneViewViewModel`、`SceneViewHost`、`SceneViewPanel`、`StatsOverlay`、`TagLayerDefaults`、`RenderExtractSystem`、`RenderScene`、`[EditorPanel]`）、06 の作業の計画（`DeferredRenderer`、`RenderView`）、このまとまりの FR-PP-01 と FR-PP-03（`PostProcessViewState`、`ExposureState`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 画像テスト（D-TST-04 の画像テスト行）。

要件: メインカメラ（Tag が MainCamera のカメラ）の出力（ポストプロセス込み）、アスペクトと解像度の指定、Stats。Camera 欄は、メインカメラの名前を出すだけで、選べない。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/MainCamera.h/.cpp` | `SDEngine::Scene::FindMainCamera(const Scene&)` | Tag が MainCamera で、有効な Camera を持つエンティティのうち、Hierarchy の順で最初のものを返す。無ければ `std::nullopt`。ECS だけを見るので Scene に置く |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp`（足す） | `RenderScene::cameras`、`RenderCamera::is_main` | Camera を持つエンティティを、Hierarchy の順で `RenderScene` に並べ、`FindMainCamera` の結果に印を付ける。名前も写す（Camera 欄に出す） |
| RenderPipeline | `RenderPipeline/ViewRenderState.h/.cpp` | `SDEngine::RenderPipeline::ViewRenderState` | ビューごとにフレームをまたいで持つもの: `VolumeStack`（カメラごと。13_Volume §3.2）、`PostProcessViewState`（LUT と露出。FR-PP-01、FR-PP-03）。Scene View と Game View が 1 つずつ持つ。ビューを作るときに作り、定常状態でヒープを確保しない |
| RenderPipeline | `RenderPipeline/DeferredRenderer.h/.cpp`（変える） | `Render(RenderGraph&, const RenderScene&, const RenderView&, ViewRenderState&)` | ビューごとの状態を受け取る形にする。`RenderView` のカメラで Volume をブレンドする |
| RenderPipeline | `RenderPipeline/GameViewLayout.h/.cpp` | `SDEngine::RenderPipeline::ComputeGameViewLayout(panel_size, aspect, resolution)` | 描く大きさと、パネルの中の描く範囲（アスペクトを保つ余白）を求める。Aspect と Res の関係は「確認したいこと」の 1 |
| RenderPipeline | `RenderPipeline/ImGui/NoCameraOverlay.h/.cpp` | `NoCameraOverlay` | メインカメラが無いとき、黒地に「メインカメラがありません」を Dear ImGui で描く（D-ENG-08。Unity の「No cameras rendering」に当たる） |
| RenderPipeline | `RenderPipeline/ImGui/StatsOverlay.h/.cpp`（変える） | — | ビューごとに出すかを持つ。Scene View と Game View で同じものを使う（FR-SV-02） |
| EditorLink | `Runtime/EditorLink/ViewHost.h/.cpp`（変える） | — | ビューの種類（Scene / Game）ごとにスワップチェーンを 1 つ持ち、同じフレームで両方描く（Q-VP-04）。Game View はメインカメラの `RenderView` で描き、ポストプロセスを通す。メインカメラが無いときは `NoCameraOverlay` を描く。ビューの種類と Stats と解像度の受け取り方は「確認したいこと」の 3 |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `GameViewState`（evt） | メインカメラの名前（無ければ空）を、変わったときだけ送る（Camera 欄に出す） |
| Editor.Core | `GameView/GameViewViewModel.cs` | `SDEngine.Editor.Core.GameView.GameViewViewModel` | Camera 欄（`GameViewState` の名前。読み取りだけ。無いときは「なし」）、Aspect（Free Aspect、16:9、16:10、4:3）、Res（1920x1080、1280x720）、Stats の切り替え。パネルの大きさと DPI から物理ピクセルを出してランタイムに送る（`SceneViewViewModel` と同じ形）。選択は `%LOCALAPPDATA%\SDEngine\Editor\` のレイアウトの設定に残す（D-ENG-52 の (7)） |
| Editor | `GameView/GameViewPanel.xaml(.cs)` | `GameViewPanel` | S-12 のツールバー（ビューの外の WPF。Q-VP-05）と、ランタイムの絵を出す領域。`[EditorPanel]` で登録する（D-EDT-09。FR-EDT-11）。AutomationId は `GameView.Toolbar.Camera`、`.Aspect`、`.Res`、`.Stats` |
| Editor | `SceneView/RuntimeViewHost.cs`（`SceneView/SceneViewHost.cs` から分ける） | `RuntimeViewHost : HwndHost` | 入れ物の子ウィンドウ（FR-SV-01 の `SceneViewHost` の中身）を Scene View と Game View で使い回す。`SceneViewHost` はこれの派生にする |
| テスト | `Tests/Runtime.Tests/Scene/MainCameraTests.cpp` | — | メインカメラが 2 つ以上のときに最初のものを選ぶこと、Tag の無いカメラを選ばないこと、無効の Camera を選ばないこと、無いときに `nullopt` |
| テスト | `Tests/Runtime.Tests/RenderPipeline/GameViewLayoutTests.cpp` | — | Aspect と Res から求めた描く大きさと余白 |
| テスト | `Tests/Editor.Tests/GameView/GameViewViewModelTests.cs` | — | 選択肢の並び（Unity の既定）、Camera 欄が選べないこと、Stats の切り替えでランタイムへ送るメッセージ |
| テストシーン | 受け入れ条件 1 のシーン | — | 「確認したいこと」の 2。メインカメラと、Tag の無いカメラ（Scene View のカメラの代わり）を違う位置に置く |

- Volume のブレンドは、Game View はメインカメラの位置と Volume Mask、Scene View は Scene View のカメラで行う（13_Volume §3.2。VolumeStack はカメラごと）。
- 自動露出と LUT の状態はビューごとに持つ（Scene View の露出が Game View に混ざらない）。
- 毎フレームのヒープ確保をしない（NFR-11、D-ENG-37）。2 つのビューの描画は、それぞれの `ViewRenderState` の使い回しで行う。

### 手順

1. `FindMainCamera` を作る。テストを先に書く（下の 1）。
2. `RenderExtractSystem` で、カメラの並びとメインカメラの印と名前を `RenderScene` に写す。
3. `ViewRenderState` を作り、`DeferredRenderer::Render` をビューごとの状態を受け取る形にする。Scene View とヘッドレス実行も同じ形にし、今までのテストシーンの候補が変わらないことを確かめる。
4. `ComputeGameViewLayout` を作る。テストを先に書く（下の 2。「確認したいこと」の 1 の答えで期待を書く）。
5. `ViewHost` を 2 つのビューに広げ、Game View をメインカメラで描く。`NoCameraOverlay` を作る。メッセージを足す（「確認したいこと」の 3）。
6. `RuntimeViewHost` を分け、`GameViewViewModel`、`GameViewPanel` を作る。テストを先に書く（下の 3）。
7. 受け入れ条件 1 のシーンを作り、ヘッドレス実行で候補を作る（「確認したいこと」の 2）。
8. エディタを起動し、Scene View と Game View を並べて、Game View にメインカメラの絵と Stats が出ることを確かめ、スクリーンショットを残す。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/MainCameraTests.cpp
TEST_CASE("FindMainCamera picks the first MainCamera in hierarchy order")
{
    SDEngine::Scene::Scene scene;
    const auto untagged = AddCamera(scene, {.tag = "Untagged"});
    const auto first = AddCamera(scene, {.tag = "MainCamera"});
    const auto second = AddCamera(scene, {.tag = "MainCamera"});
    CHECK(SDEngine::Scene::FindMainCamera(scene) == first);
    MoveInHierarchy(scene, second, /*index=*/0);                       // Hierarchy の順を入れ替える
    CHECK(SDEngine::Scene::FindMainCamera(scene) == second);
    CHECK(SDEngine::Scene::FindMainCamera(SDEngine::Scene::Scene{}) == std::nullopt);
}

// Tests/Runtime.Tests/RenderPipeline/GameViewLayoutTests.cpp
TEST_CASE("a 16:9 aspect in a 4:3 panel letterboxes the image")
{
    const auto layout = ComputeGameViewLayout({800, 600}, GameViewAspect::Ratio16x9, GameViewResolution::Panel);
    CHECK(layout.render_size == SDEngine::UInt2{800, 450});
    CHECK(layout.viewport_offset == SDEngine::UInt2{0, 75});
}
```

```csharp
// Tests/Editor.Tests/GameView/GameViewViewModelTests.cs
[Fact]
public void Toolbar_choices_follow_the_unity_defaults_and_the_camera_is_read_only()
{
    var viewModel = new GameViewViewModel(new FakeRuntimeConnection());
    Assert.Equal(["Free Aspect", "16:9", "16:10", "4:3"], viewModel.AspectChoices);
    Assert.Equal(["1920x1080", "1280x720"], viewModel.ResolutionChoices);
    Assert.False(viewModel.IsCameraSelectable);
}
```

- `GameViewLayoutTests` の `GameViewResolution::Panel` は、「確認したいこと」の 1 の案（Res の「パネルの大きさ」）で書いた。答えが違えば期待を書き直す。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | エディタを通さず、ヘッドレス実行（FR-TST-01）で、Game View と同じ経路（メインカメラ、ポストプロセス込み、指定の解像度）で描き、`--compare <候補> --debug-layer --gpu-validation` で比べる（D-TST-04 の画像テストの行。承認前は候補との差。U-03-4）。メインカメラとは違う位置に Tag の無いカメラを置き、出力がメインカメラの絵であることを確かめる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （関連）メインカメラの選び方 | `MainCameraTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）アスペクトと解像度 | `GameViewLayoutTests`（doctest）、`GameViewViewModelTests`（xUnit） | 同上 |
| （関連）エディタでの表示 | エディタで Game View を開き、メインカメラの出力と Stats が出ること、Scene View と同じフレームで両方が動くことを手で確かめ、スクリーンショットを残す（L3 の代わりにはしない） | スクリーンショット |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。仕様書 §1 の「先に要る機能」）、Exposure（自動・物理カメラ）（FR-PP-03。ビューごとの露出）
- ランタイム画像の Scene View 表示（FR-SV-01）、ビューポート内オーバーレイ表示（FR-SV-02）
- Inspector のヘッダ（FR-INS-01。Tag）、ドッキングとレイアウトの復元（FR-EDT-04）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 実装で確かめること

- 今のヘッドレス実行（FR-TST-01）が、シーンのどのカメラで描いているか（最初の Camera か、Tag を見ているか）と、描く大きさの決め方。Game View と同じ経路に替えたとき、前のテストシーンの候補が変わらないこと（変わるなら D-TST-12 で扱う）。
- Q-VP-04 の「同じフレームで両方描く」で、2 つのスワップチェーンの Present の順と待ち（片方のビューが隠れているとき）。
- Scene View のカメラの `ViewRenderState` と、Game View のものを分けたとき、Rendering Debugger（FR-DBG-06 の Volume のパネルなど）がどちらのビューを見るか。今の決まり（メインカメラを選ぶ購読）のままで足りるか。

### 確認したいこと

1. Aspect と Res の関係。S-12 は Aspect と Res を別の欄に持つが、決めたことの Res の選択肢（1920x1080、1280x720）に「パネルの大きさ」が無く、Res を固定したときに Aspect（16:10、4:3 など）が何を意味するかが決まっていない（Unity は 1 つの欄に、アスペクトと固定の解像度を並べる）。案: Res の先頭に「パネルの大きさ」（既定）を足す。Res が「パネルの大きさ」のときは、Aspect の比でパネルに収まる最大の大きさで描く（余白は黒）。Res を固定したときは、その解像度で描いてパネルに収まるよう縮め、Aspect の欄は無効にする。
2. 受け入れ条件 1 の画像テストのシーンと解像度の渡し方。決めたことは「シーンは `test_pp_tonemapping`、指定の解像度」だが、FR-TST-01 の CLI は候補の PNG の名前からシーンを決めるので、`test_pp_tonemapping` の候補（FR-PP-01）と別の候補にできず、解像度を渡す引数も無い。案: `test_pp_tonemapping` を写して Tag の無いカメラを足した `Tests/Scenes/test_game_view.scene` を作り（テストシーンの一覧 FR-TST-04 と 40_検証 §3.8 に足す）、Runtime.exe に `--resolution <幅>x<高さ>` を足して 1920x1080 で撮る。ヘッドレス実行はいつも Game View と同じ経路（メインカメラ）で描く。
3. Game View のためのメッセージ。21_通信と同期 には、ビューが Scene View か Game View かを伝える項目と、Game View の Stats の切り替え、解像度（Res）の指定の送り方が無い。案: `ViewAttach` に `kind`（`scene` / `game`）を足し、`SetViewOptions` に `viewId` ごとの `showStats` と `resolution`（`panel` か幅と高さ）を足す。メインカメラの名前は新しいイベント `GameViewState` で送る（21_通信と同期 の変更）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Aspect と Res の選択肢は Unity の Game View の既定に合わせ、Aspect は Free Aspect、16:9、16:10、4:3、Res は 1920x1080、1280x720 から始める。
- 画像テストは、エディタを通さず、ヘッドレス実行でメインカメラの出力を指定の解像度で撮る。メインカメラは Scene View のカメラと違う位置に置く。シーンは `test_pp_tonemapping`（FR-PP-01）。
- メインカメラが無いときは黒地に「メインカメラがありません」と出す。2 つ以上のときは Hierarchy の順で最初のものを使う。

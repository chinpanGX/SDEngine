# FR-SV-08 描画モード切替とデバッグ表示

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、§4 の S-05 と「一番上の行は WPF のツールバー」）、[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) の Q-DBG-04（Material / Lighting パネルと設定を共有する）、Q-VP-05（ツールバーはビューの外の WPF）、置き場所（D-ENG-52）、D-TST-11、[coding-style](../../rules/coding-style.md)、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は 03 の作業の計画（`SceneViewToolbarViewModel`、`SceneViewToolbar.xaml`、`EditorLink::ViewHost`、`EditorLink::ViewOptions`）に合わせた。

### 受け入れ条件（仕様書のまま）

モードごとの画像テスト。単純なシーンで画素値が解析的に決まる基準を足す: Albedo 表示は基底色（線形）と ±1/255、Normal 表示は既知の面の法線の符号化値と ±2/255、Wireframe は三角形の辺の上の画素が線色で、内側が背景色

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/DrawMode.h` | `SDEngine::RenderPipeline::DrawMode`、`DebugViewMode` | `DrawMode` は `Shaded`、`Wireframe`、`ShadedWireframe`。`DebugViewMode` は `None`（ツールバーの表示は Lit）、`Albedo`、`Normal`。残りの項目は Material / Lighting のデバッグ表示（FR-DBG-07）で後ろに足す（値は振り直さない。D-ENG-62 (1)）。名前は URP の Rendering Debugger にそろえる |
| RenderPipeline | `RenderPipeline/Debug/DebugViewSettings.h/.cpp` | `SDEngine::RenderPipeline::DebugViewSettings` | 今の描画モードとデバッグ表示。`SetDrawMode()`、`SetDebugViewMode()`、`GetRevision()`（変わるたびに増やす）。Scene View と Rendering Debugger のどちらから変えても、同じ値を書き換える（Q-DBG-04）。ビューごと（`viewId` ごと）に持つ（決めたこと 5） |
| RenderPipeline | `RenderPipeline/RenderView.h`（足す） | `RenderView::draw_mode`、`debug_view_mode` | `DeferredRenderer` が、ビューごとに今のモードを受け取る |
| RenderPipeline | `RenderPipeline/Passes/DebugViewPass.h/.cpp` | `SDEngine::RenderPipeline::AddDebugViewPass()` | GBuffer から選んだ項目を、線形の値のまま `R16G16B16A16_FLOAT` のデバッグの描画先に書く。デバッグ表示は露出とトーンマップを通さない。Albedo は GBuffer0 の RGB（`_SRGB` の形式から読むので線形）、Normal はワールド空間の法線を n × 0.5 + 0.5 で色にする（URP の Rendering Debugger と同じ）。最後に出力（`R8G8B8A8_UNORM_SRGB`）へ写す |
| RenderPipeline | `RenderPipeline/Passes/WireframePass.h/.cpp` | `SDEngine::RenderPipeline::AddWireframePass()` | PSO の塗りつぶしを線（`D3D12_FILL_MODE_WIREFRAME`）にして、三角形の辺を黒で描く。Wireframe では Scene View のクリア色の上に、Shaded Wireframe では Shaded の絵（トーンマップのあと）の上に重ねる |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（足す） | — | `draw_mode` が Wireframe のときは Shaded のパスを登録せず、クリアと `WireframePass` だけ。`debug_view_mode` が `None` 以外のときは、Deferred Lighting から Tonemap までの代わりに `DebugViewPass` を登録する（RenderGraph のカリング（FR-RG-03）で使わないパスが外れる形にする） |
| RenderHardwareInterface | `RenderHardwareInterface/PipelineState.h/.cpp`（足す） | `GraphicsPipelineDesc::fill_mode` | 塗りつぶしと線 |
| シェーダ | `Runtime/Shaders/DebugView.hlsl`、`Runtime/Shaders/Wireframe.hlsl` | `VSMain`、`PSMain` | 上の 2 つのパスのシェーダ。法線のデコードは `GBufferEncoding.hlsli`（FR-RND-01） |
| EditorLink、Editor.Core | `Runtime/EditorLink/Protocol/Messages.h`、`SceneView/SceneViewOptions.cs`（足す） | `SetViewOptions` の `renderMode`（`drawMode`、`debugViewMode`） | FR-SV-03 の `SceneViewOptions` と `SetViewOptions` の本文に、描画モードとデバッグ表示の値（`renderMode{drawMode, debugViewMode}`。FR-EDT-03 で型情報に足した `struct`）を足し、生成物を書き直す。送るのは `SceneViewOptions` だけで、いつも今の値をすべて載せて送る（FR-SV-03 の決めたこと（2026-11-23）の 1）。決めたこと 4 |
| EditorLink | `Runtime/EditorLink/ViewOptions.h/.cpp`（足す） | 描画モードとデバッグ表示の受け取り | `SetViewOptions` の `renderMode` を受け、`DebugViewSettings` に入れる（D-ENG-52）。ほかの値と同じく、受けた本文で丸ごと置き換える |
| Editor.Core | `SceneView/SceneViewToolbarViewModel.cs`（足す） | `DrawModes`、`SelectedDrawMode`、`DebugViewModes`、`SelectedDebugViewMode` | ツールバーの Shaded と Debug の選択。選んだら `SceneViewOptions` の `RenderMode` を変える（送るのは `SceneViewOptions`）。ランタイムから今の値が届いたら表示を直す（Q-DBG-04。Rendering Debugger から変えたとき。届くメッセージはイベント `RenderModeChanged`。決めたこと 6） |
| Editor | `SceneView/SceneViewToolbar.xaml`（足す） | Shaded と Debug のドロップダウン | WPF のツールバー（Q-VP-05）。AutomationId は `SceneView.Toolbar.DrawMode`、`SceneView.Toolbar.DebugView` |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DebugViewTests.cpp` | — | Albedo、Normal、Wireframe の画素値を、sRGB に変える前の値で読み戻して判定する（doctest の GPU のテスト。D-TST-11） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DebugViewSettingsTests.cpp` | — | 値を変えると `GetRevision()` が増えること、`DeferredRenderer` が `None` 以外のときに Tonemap を登録しないこと（`GetCompiledGraph()`。FR-RG-03） |
| テスト | `Tests/Editor.Tests/SceneView/SceneViewToolbarViewModelTests.cs`（足す） | — | モードを変えると、今の値をすべて載せた `SetViewOptions` が 1 件出て、`renderMode` が選んだ値になること。ランタイムから届いた値で選択が変わり、そのときは送り返さないこと |
| テストシーン | `Tests/Scenes/test_debug_view.scene` | — | モードごとの画像テストのシーン。既知の基底色の平面と、法線の向きが違う 3 面が見える箱、内蔵の Sphere（FR-PLC-03）。カメラは固定。マニフェストには、モードごとに `test_debug_view_<モード名>` の項目を足す |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- デバッグ表示の項目の一覧は、FR-DBG-07 と同じにする（Q-DBG-04）。この要件では、受け入れ条件にある Albedo と Normal を先に作り、残りの項目は FR-DBG-07 で足す。
- ヘッドレス実行でモードを選ぶ起動の引数（`--draw-mode`、`--debug-view`）を Runtime.exe に足す。40_検証 の起動の引数の注に、名前を足す（「名前を書いていない引数は、作るときに名前を決めてこの注に足す」）。

### 手順

1. `DrawMode`、`DebugViewMode`、`DebugViewSettings` を作る。テストを先に書く（下の 1）。
2. `DebugViewPass` と `DebugView.hlsl`、`WireframePass` と `Wireframe.hlsl` を作り、`DeferredRenderer` でモードに合わせて登録する。
3. `DebugViewTests` を書いて通す（下の 2〜4）。
4. Runtime.exe に `--draw-mode` と `--debug-view` を足し、`test_debug_view.scene` をモードごとに描いて候補を作る。`RunTests.bat` の L2 の節が、マニフェストの項目ごとの引数で描けるようにする。
5. `SceneViewOptions` と `SetViewOptions` の本文に `renderMode` を足し（決めたこと 4）、`EditorLink::ViewOptions` で受けて `DebugViewSettings` に入れる。
6. `SceneViewToolbarViewModel` とツールバーのドロップダウンを作る。テストを先に書く（下の 5）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/DebugViewTests.cpp
TEST_CASE("albedo debug view writes the linear base color within 1/255")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    constexpr SDEngine::Float4 BASE_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};  // sRGB の 8bit で正確に表せる値から作る
    const RenderScene scene = MakeFacingPlaneScene(BASE_COLOR);          // 画面いっぱいの平面
    const FloatImage debug = RenderDebugTarget(gpu, scene, {.debug_view_mode = DebugViewMode::Albedo});
    const SDEngine::Float4 expected = GBufferRoundTrip(BASE_COLOR);      // R8G8B8A8_SRGB に書いて読んだ線形の値
    CHECK(CountPixelsOutside(debug, CenterRegion(debug), expected, GetTolerance("debug_view_albedo")) == 0);  // 1/255
}

TEST_CASE("normal debug view writes n * 0.5 + 0.5 within 2/255 for the three visible faces")
{
    // 箱の +X、+Y、-Z の面の中央の画素が、(1, .5, .5)、(.5, 1, .5)、(.5, .5, 0) と 2/255 以内
}

TEST_CASE("wireframe draws the edges in black and leaves the interior at the clear color")
{
    // 既知の三角形 1 つを Wireframe で描く。CPU で辺を通る画素（FR-RHI-02 の ReferenceRasterizer で辺の上と判定した画素）が黒、
    // 辺から 2 画素以上内側の画素がクリア色
}
```

```csharp
// Tests/Editor.Tests/SceneView/SceneViewToolbarViewModelTests.cs
[Fact]
public void Selecting_a_debug_view_sends_one_message()
{
    var channel = new FakeRuntimeChannel(connected: true);
    var toolbar = new SceneViewToolbarViewModel(new SceneViewOptions(viewId: 1, channel));  // FR-SV-03、FR-SV-06 と同じ形
    toolbar.SelectedDebugViewMode = DebugViewMode.Albedo;
    var sent = Assert.Single(channel.Sent<SetViewOptions>());   // いつも全部の値を載せる（FR-SV-03）
    Assert.Equal(DebugViewMode.Albedo, sent.RenderMode.DebugViewMode);
}

[Fact]
public void A_value_from_the_runtime_updates_the_selection_without_echo()
{
    // ランタイムから Normal が届くと SelectedDebugViewMode が Normal になり、送った SetViewOptions は 0 件（届くメッセージは `RenderModeChanged`。決めたこと 6）
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| モードごとの画像テスト | Shaded / Wireframe / Shaded Wireframe と、デバッグ表示の Albedo と Normal を、ヘッドレス実行（FR-TST-01）で `test_debug_view` を描いて候補（`Tests/Images/test_debug_view_<モード名>.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| Albedo 表示が基底色（線形）と ±1/255 | `DebugViewTests` の Albedo（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行 |
| Normal 表示が法線の符号化値と ±2/255 | `DebugViewTests` の Normal | `Build/test-results.txt` の該当行 |
| Wireframe の辺が線色、内側が背景色 | `DebugViewTests` の Wireframe | `Build/test-results.txt` の該当行 |
| （補助）ツールバーの選択とメッセージ | `SceneViewToolbarViewModelTests`（L1） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、固定露出と暫定トーンマップ（FR-RND-02）
- ランタイム画像の Scene View 表示（FR-SV-01）、Scene View のカメラ操作（FR-SV-03 の `SceneViewOptions` と `SetViewOptions`）、Gizmos メニュー（FR-SV-06 の `ViewOptions` とツールバー）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、パスのカリング（FR-RG-03）

### 実装で確かめること

- GBuffer0（`R8G8B8A8_SRGB`）を経た基底色の線形の値（`GBufferRoundTrip`）が、テストの期待に使えるほど決まった値になるか（sRGB の変換の丸めは GPU の実装で違いうるので、±1/255 に入るかを測ってログに書く）。
- 線の描画の画素の決まり（D3D12 の線のラスタライズ規則）で、辺の上の画素が CPU の判定と一致するか。一致しない画素が出るときは、辺から 1 画素の範囲を判定から外す形で期待を書き直す前に、原因を記録する。
- Shaded Wireframe の線を、トーンマップのあとの絵に重ねたとき、線の色が黒のまま出ること（出力が sRGB の描画先なので 0 は 0）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. デバッグ表示は露出とトーンマップを通さない。読み戻しは sRGB に変える前の値で比べる。
2. Normal 表示は、ワールド空間の法線を n × 0.5 + 0.5 で色にする（URP の Rendering Debugger と同じ）。
3. Wireframe の線は黒、背景は Scene View のクリア色。PSO の塗りつぶしを線にして描く。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-15）

4. 描画モードとデバッグ表示を送るメッセージ（前の確認したいことの 1）: 案 (a)。FR-SV-03 の `SceneViewOptions` と `SetViewOptions`（いつも今の値をすべて載せて送る）に、`renderMode`（`drawMode` と `debugViewMode`）を足す。FR-SV-06 の `gizmos`、FR-PLC-04 の `snap` と同じ置き方。案 (b)（Material / Lighting のパネルのウィジェットを `DebugSetWidget` で書き換える形）は、このメッセージには使わない。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

5. 自己解決（D-PH-31）: 描画モードとデバッグ表示（`DebugViewSettings`）は、ビューごと（`viewId` ごと）に持つ。`SetViewOptions` はもともと `viewId` ごとなので、受けた `renderMode` はそのビューの設定に入れる。Rendering Debugger（FR-DBG-07）のパネルが読み書きするのは「対象のビュー」の設定で、対象のカメラの選択（S-07 の上の行）ができるまでは、最初に作った Scene View のビューを対象にする（Q-DBG-04 の共有は、このビューとのあいだで成り立つ）。Game View には掛けず（既定の Lit のまま）、ヘッドレスの描画は起動の引数（`--draw-mode`、`--debug-view`）の値を、描く 1 つのビューの設定に入れる。理由: ビューごとに持てば、あとで Game View や 2 つ目の Scene View に掛けるときも、対象のビューを選ぶだけで済む。
6. 自己解決（D-PH-31）: ランタイムからエディタへのイベント `RenderModeChanged{viewId, renderMode}` を足す。ランタイムは、`SetViewOptions` 以外（Rendering Debugger のパネルの `DebugSetWidget`）で設定が変わったときだけ送る。ツールバーは受けた値で選択を直し、`SetViewOptions` を送り返さない（テストコードの 2 件目）。メッセージは C++ の 1 か所に登録し、C# は生成する（U-14）。理由: ツールバーが Rendering Debugger の購読（`DebugSubscribe`）に頼らずに済み、パネルを開いていないときも値がそろう。

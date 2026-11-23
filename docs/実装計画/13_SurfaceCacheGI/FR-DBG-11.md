# FR-DBG-11 GI デバッグパネル

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§3.5、§4 の S-14）、D-GI-09、Q-DBG-01（ウィジェットの種類）、Q-DBG-05、D-DBG-06、D-EDT-16、D-TST-11、D-ENG-52、[40_検証](../../仕様書/品質/40_検証.md) §2 の注（GI の Debug View と画素の座標を選ぶ引数）、§3.6、§3.7、[coding-style](../../rules/coding-style.md)、[csharp-editor](../../rules/csharp-editor.md) から作った。パネルの登録とウィジェットは「Rendering Debugger の登録の仕組み」（FR-DBG-01。`IDebugPanel`、`SDENGINE_DEBUG_PANEL`、`DebugWidgetKind`）、パスの時間は「パスごとの GPU 時間」（FR-DBG-03。`PassTiming`）、クリックの経路は「クリック選択」（FR-SV-04。`PickAt`）、ヘッドレスでウィジェットを選ぶ引数とマニフェストの欄は「トゥーン用デバッグパネル」（FR-DBG-09 の決めたこと 2）と「時間を固定したアニメーション」（FR-ANIM-02 の決めたこと 3）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

表示ごとの画像テスト（D-TST-04 の画像テスト行）。

表示: GI Only、Cell Index、Sample Count、Patch Age、Hash Occupancy（グラフ）、レイの可視化。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheDebugPanel` | Rendering Debugger の GI パネル（タブ名 `GI`）。`SDENGINE_DEBUG_PANEL` で自己登録する（FR-DBG-01）。ウィジェット（S-14 の並び）: `debugView`（Enum: Off / GI Only / Cell Index / Sample Count / Patch Age）、`rayVisualization`（Bool）、`selectedPixelX` と `selectedPixelY`（Int。決めたことの 2）、`resetCache`（Button。FR-LGT-02 で働きを足す）、説明の `ReadOnlyValue`、`hashOccupancy`（LineGraph。決めたこと 4）、パッチ数と Allocate / Trace / Resolve の時間（ReadOnlyValue） |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheDebugViewPass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheDebugViewPass` | Debug View の 4 つの表示を出力に描く（決めたこと 5 の色の決まり）。GI Only は、Deferred Lighting の「間接拡散の項だけを出す」モード（FR-GI-04 の決めたことの 1）を使い、このパスは何もしない。露出とトーンマップは通さない（決めたこと 5） |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheRayVisualizationPass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheRayVisualizationPass` | 選んだ画素の位置と法線からパッチを引き、そのパッチから Trace と同じ乱数で出したレイ（Sample Count 本）を、当たった点までの線で描く（深度テストあり。当たらなかったレイは 2 m の長さで別の色）。線の頂点は compute で作り、間接描画する |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheStatistics.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheStatistics` | 使用数のカウンタ（FR-GI-03）を GPU から読み戻す（`Readback`。フレームリソースの数だけ遅れる）。Hash Occupancy = 使用数 / 容量。Realtime GI の状態パネル（FR-LGT-02）も同じ値を使う |
| シェーダ | `Runtime/Shaders/SurfaceCache/DebugView.hlsl`、`RayVisualization.hlsl` | `CSMain`、`VSMain`、`PSMain` | 上の 2 つのパス（置き場所は D-ENG-52） |
| Runtime.exe | `Runtime/Runtime/main.cpp`（FR-DBG-09 で足した `--debug-widget`） | — | ヘッドレス実行で GI パネルのウィジェットを選ぶ（`--debug-widget GI/debugView=CellIndex` など。決めたこと 6）。名前を 40_検証 の起動の引数の注に足す |
| Editor.Core | `Debugger/DebugWidgetViewModelFactory.cs`（FR-DBG-01 で作ったもの。確かめる） | — | LineGraph のウィジェットを、受けた値の時系列のグラフにする（FR-DBG-01 で作った部品を使う。足りなければ足す） |
| Editor.Core | `SceneView/ScenePickHandler.cs`（FR-SV-04 で作ったもの。足す） | `ScenePickHandler` | GI パネルを開いていて Ray visualization が ON のとき、Scene View でクリックした画素の座標（`PickAt` で送った座標）を、`selectedPixelX`、`selectedPixelY` のウィジェットに `DebugSetWidget` で書く（選択のピックはそのまま行う） |
| 画像 | `Tests/Images/test_cornell_box_gi_<表示>.png` の 5 枚 | — | `gi_only`、`cell_index`、`sample_count`、`patch_age`、`rays`。マニフェストの項目は `scene` が `test_cornell_box`、`args` に `--debug-widget` と `--frames 64`（決めたこと 6） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheStatisticsTests.cpp` | — | Hash Occupancy の CPU テスト（D-DBG-06）。パネルが書く値が、GPU から読み戻した使用数 / 容量と一致する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheDebugPanelTests.cpp` | — | パネルの定義（ウィジェットの名前、種類、並び）が S-14 のとおり |
| テスト | `Tests/Editor.Tests/Debugger/SurfaceCacheDebugPanelViewModelTests.cs` | — | Hash Occupancy のグラフの ViewModel が、受けた値を時系列に並べる（D-DBG-06）。クリックで `DebugSetWidget` が 2 つ送られる |

- SCGI オーバーライドの拡張項目の Debug View は作らない（Q-DBG-05）。表示はこのパネルにまとめる（D-GI-09）。
- 画像の比較は画像比較 CLI（`Runtime.exe --compare`。FR-TST-01）で行い、`RunTests.bat` の L2 の行に出る（D-TST-11）。許容値は D-TST-04 の画像テスト行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）。

### 手順

1. `SurfaceCacheDebugPanel` の定義だけを作り、`SurfaceCacheDebugPanelTests`（下の 1）と、FR-DBG-01 の ViewModel テストに GI パネルの要素を足して通す。
2. `SurfaceCacheStatistics` を作り、`SurfaceCacheStatisticsTests`（下の 2）を通す。
3. `SurfaceCacheDebugViewPass` と `DebugView.hlsl` を作り、4 つの表示を出す。
4. `SurfaceCacheRayVisualizationPass` を作る。
5. エディタ: LineGraph の表示を確かめ、Scene View のクリックの経路を足す。`SurfaceCacheDebugPanelViewModelTests`（下の 3）を通す。
6. ヘッドレス実行で 5 枚を描き、候補を作ってマニフェストに登録する（承認待ち）。同じ条件で 2 回描いて差が 0 か確かめる（決めたこと 7）。
7. `RunTests.bat` を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheDebugPanelTests.cpp
TEST_CASE("the GI panel describes the S-14 widgets in order")
{
    const auto definition = DescribePanelForTest<SDEngine::RenderPipeline::SurfaceCacheDebugPanel>();
    CHECK(definition.tab == "GI");
    CHECK(WidgetNames(definition) == std::vector<std::string>{"debugView", "rayVisualization", "selectedPixelX", "selectedPixelY",
                                                              "resetCache", "description", "hashOccupancy", "patches",
                                                              "allocateMs", "traceMs", "resolveMs"});
    CHECK(FindWidget(definition, "hashOccupancy").kind == SDEngine::DebugWidgetKind::LineGraph);
    CHECK(FindWidget(definition, "resetCache").kind == SDEngine::DebugWidgetKind::Button);
}

// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheStatisticsTests.cpp
TEST_CASE("hash occupancy written by the panel equals the read-back counter over the capacity")
{
    GpuTestContext gpu;
    const RenderScene scene = LoadTestScene("test_cornell_box");
    SurfaceCacheRun run(gpu, scene);
    run.RenderFrames(16);
    const uint32_t used = run.ReadBackUsedPatchCount();  // 統計を通さずに直接読む
    const DebugValues values = run.WritePanelValues<SurfaceCacheDebugPanel>();  // 読み戻しの遅れを待ってから書く
    CHECK(values.GetFloat("hashOccupancy") == doctest::Approx(static_cast<float>(used) / run.Capacity()));
    CHECK(values.GetString("patches") == std::format("{:L} / {:L}", used, run.Capacity()));
}
```

```csharp
// Tests/Editor.Tests/Debugger/SurfaceCacheDebugPanelViewModelTests.cs
[Fact]
public void HashOccupancyGraphKeepsTheLatestValuesInOrder()
{
    var panel = DebugPanelTestFactory.Create(SurfaceCacheDebugPanelDefinition.Json);
    foreach (var value in new[] { 0.1, 0.2, 0.3 })
    {
        panel.ApplyValues(new { hashOccupancy = value });
    }
    var graph = Assert.IsType<LineGraphWidgetViewModel>(panel.Widget("hashOccupancy"));
    Assert.Equal(new[] { 0.1, 0.2, 0.3 }, graph.Points.TakeLast(3));
}

[Fact]
public void ClickInSceneViewWritesTheSelectedPixel()
{
    var (handler, link) = ScenePickHandlerTestFactory.CreateWithGiPanelOpen(rayVisualization: true);
    handler.OnClicked(new PixelPosition(640, 360));
    Assert.Equal(new[] { ("GI", "selectedPixelX", "640"), ("GI", "selectedPixelY", "360") }, link.SentDebugSetWidgets);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| GI Only、Cell Index、Sample Count、Patch Age の画像テスト | Debug View を 1 つずつ `--debug-widget GI/debugView=<表示>` で選んでヘッドレスで描き、候補と比べる（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）。Cell Index の色はキーから決まる値にする（決めたこと 5） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| レイの可視化の画像テスト | `--debug-widget GI/rayVisualization=true --debug-widget GI/selectedPixelX=128 --debug-widget GI/selectedPixelY=160` で画素の座標を直接与えて描き、候補と比べる | 同上 |
| Hash Occupancy（グラフ） | 画像テストにしない（D-DBG-06。UI の画素は比べない。[40_検証](../../仕様書/品質/40_検証.md) §3.6）。`SurfaceCacheStatisticsTests` で値を、`SurfaceCacheDebugPanelViewModelTests` でグラフの並びを確かめる | `Build/test-results.txt` の該当行 |
| パネルが登録内容から組み立てられる | `SurfaceCacheDebugPanelTests` と、FR-DBG-01 の ViewModel テストに GI パネルの要素がそろうことを足す | `Build/test-results.txt` の該当行 |
| （補助）Scene View のクリックで画素を選ぶ | `SurfaceCacheDebugPanelViewModelTests` の 2 つ目 | 同上 |
| （D-TST-12）前のテストシーンの候補画像 | Debug View の既定は Off で、Off のときは何も描かないので、前の候補は変わらない（扱い (1)） | `Build/test-results.txt` の L2 の行 |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release。パネルを購読していないとき、と購読しているとき） | `Build/test-results.txt` |

### 先に要るもの

- SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04）
- Rendering Debugger の登録の仕組み（FR-DBG-01）、パスごとの GPU 時間（FR-DBG-03）、トゥーン用デバッグパネル（FR-DBG-09。`--debug-widget`）
- クリック選択（FR-SV-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 実装で確かめること

- 同じ引数で 2 回描いたとき、Sample Count と Patch Age の画像が一致するか（パッチの確保の順がスレッドの順で変わると、Schedule で選ばれるパッチが変わりうる）。一致しないときは決めたこと 7 に従う。
- `--debug-widget` の値の書き方（Int と Bool の文字列）が、FR-DBG-09 で作った読み方で通るか。
- `--frames` を共通の引数とマニフェストの `args` の両方に書いたとき、Runtime.exe が後の値を使うか（決めたこと 6）。
- Hash Occupancy のグラフの点の数（LineGraph の長さ）が、統計の更新の間隔（21_通信と同期）で何秒分になるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Hash Occupancy のグラフは、ランタイムが送る値が GPU から読み戻した値と一致することを CPU テストで、グラフの ViewModel が値を並べることを ViewModel テストで確かめる。画像テストは、ランタイムが描く 4 つの表示とレイの可視化だけにする（D-DBG-06 と同じ）。
2. レイの可視化の画素は、パネルのウィジェットに「選んだ画素の座標」を持たせて選ぶ。Scene View のクリックはその値を書き、テストは座標を直接与える。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: 「選んだ画素の座標」は X と Y の 2 つの Int のウィジェット（`selectedPixelX`、`selectedPixelY`。Q-DBG-01 に 2 次元の整数の種類が無いため）にし、Scene View のクリックは 2 つの `DebugSetWidget` を続けて送る。理由: ウィジェットの種類を足さずに S-14 の X と Y の欄になり、種類を足すときもパネルの定義だけを直せばよい。
4. 自己解決（D-PH-31）: Hash Occupancy の LineGraph の長さは 暫定値 300 点（統計の更新ごとに 1 点）にする。値は 0〜1 で送り、表示で % にする。理由: S-14 の図の横軸に足りる長さで、長さはパネルの定義の 1 つの値で変えられる。
5. 自己解決（D-PH-31）: 表示の色の決まりは、Cell Index = キーの `HashPatchKey()` の下位 24bit を RGB にした色（乱数でなくキーから決まる）、Sample Count = n を 0〜64 で黒から白、Patch Age = 今のフレーム − 確保したフレーム（FR-GI-03 の決めたこと 4）を 0〜300 フレームで青から赤。どれも露出とトーンマップを通さず、出力にそのまま書く（GI Only だけは合成の経路なので通す）。範囲の値は `DebugView.hlsl` の定数に置く。理由: 画像が露出や乱数に左右されず、範囲を変えるときも定数だけで済む。
6. 自己解決（D-PH-31）: 5 枚の画像は、マニフェストの項目の `scene` に `test_cornell_box`、`args` に `--debug-widget GI/debugView=<表示>`（レイは `rayVisualization` と `selectedPixelX`、`selectedPixelY`）と `--frames 64` を書く（FR-ANIM-02 の決めたこと 3、FR-DBG-09 の決めたこと 2）。`--frames` が共通の引数と重なったときは、Runtime.exe は後に書いた値を使う（引数の読み方を、同じ名前の 2 回目で上書きする形にする。重なりを誤りにしている場合は、L2 が `args` に `--frames` がある項目で共通の `--frames` を省く）。理由: キャッシュが埋まるまで回す画像を、`RunTests.bat` を変えずにマニフェストだけで描ける。
7. 自己解決（D-PH-31）: 同じ引数で 2 回描いて Sample Count か Patch Age が一致しないときは、Allocate の確保を決定的にする（同じキーを入れる複数のスレッドのうち、画素の番号が最小のものが確保する形にする）。許容値は変えない。理由: 画像テストの意味を保ったまま、直す場所が Allocate の 1 か所に決まる。

# FR-DBG-02 Display Stats

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§4 の「パネルと、先に要る機能」、3.3 節の Q-DBG-02、3.5 節）、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、決定記録、規約から作った。Rendering Debugger の登録の仕組み（FR-DBG-01）に、パネルを 1 つ足す。GPU の時間は、パスごとの PIX マーカーとタイムスタンプ（FR-RG-05。02 で作る）の GPU タイマから取る。

### 受け入れ条件（仕様書のまま）

1. 値の取得の単体テスト。
2. UI 自動化（FlaUI）: FPS、CPU / GPU 時間の要素が存在し、再生中に 1 秒の間に表示の文字が 2 回以上変わる。
3. ViewModel テスト: 履歴のグラフの点の数が、履歴の長さと一致する。

要件の本文: Display Stats: FPS、CPU / GPU のフレーム時間とその履歴。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/FrameStats.h/.cpp` | `SDEngine::FrameStats` | フレームごとの CPU 時間と GPU 時間（ミリ秒）を受け取り、FPS、今の CPU / GPU 時間、履歴を出す。FPS は、履歴の CPU 時間の平均の逆数（1000 / 平均ミリ秒）。1 フレームの逆数は揺れて読めないため。履歴は作るときに長さを決めた固定の輪のバッファで持ち（既定 120 フレーム。60 fps で 2 秒）、毎フレームの `AddFrame` はヒープを確保しない（D-ENG-37）。`GetCpuHistory()` / `GetGpuHistory()` は `std::span<const float>` |
| RenderPipeline | `RenderPipeline/DisplayStatsPanel.cpp`（FR-DBG-01 の決めたこと。テストできるように RenderPipeline に置く） | `DisplayStatsPanel` | `SDENGINE_DEBUG_PANEL` で登録するパネル。ウィジェットは FPS、CPU 時間、GPU 時間（`ReadOnlyValue`）と、CPU / GPU の履歴（`LineGraph`。長さは `FrameStats` の履歴の長さ）。値は `FrameStats` から書く |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | — | メインループで、1 フレームの CPU 時間（メインループの 1 回の初めから、Present を呼び終えるまで。Present の待ちを含む）と、GPU タイマのフレームの時間（02 の FR-RG-05 の `GpuTimer::GetFrameMilliseconds()`。フレームの最初と最後のタイムスタンプ `BeginFrame` / `EndFrame` の差）を `FrameStats` に入れる。読めた値が新しいフレームのもの（`GetTimingsFrame()` が前に入れたフレームより新しい）ときだけ GPU 時間を入れ替える。FR-EDT-03 で作った `StatsSender` に渡す `StatsSample` の CPU / GPU 時間を、`FrameStats` の今の値（GPU 時間を含む。FR-EDT-03 では GPU 時間は負の値＝未計測）に替える。`StatsSender`、`StatsHandler`、`StatusBarViewModel.SetStats` は FR-EDT-03 と FR-EDT-05 で作ったものを使い、変えない |
| Editor.Core | `Debugger/LineGraphWidgetViewModel.cs`（FR-DBG-01 で作ったもの） | `Points` | 受け取った履歴を点の並びにする。点の数は定義の長さ |
| UI テスト | `Tests/Editor.UiTests/Debugger/DisplayStatsTests.cs` | — | 受け入れ条件 2 |

- 値はパネルを `DebugSubscribe` したときだけ `DebugValues` で送る。Display Stats は Stats の扱いで 10 Hz まで（3.5 節、Q-DBG-02）。
- GPU 時間は、GPU タイマの結果が読めたフレームの分だけ入る（数フレーム遅れる）。遅れて入った値も、そのフレームの値として履歴に入れる。
- `Stats` イベントの送信（`StatsSender`）とステータスバーへのつなぎ（`StatsHandler` → `StatusBarViewModel.SetStats`）は FR-EDT-03 が作る。この要件は、main.cpp で `StatsSender` に渡す値を `FrameStats` に替えるだけで、送信とつなぎを作り直さない。ビューポートの Stats（FR-SV-02）は、その要件で作る。

### 手順

1. `FrameStats` のテストを先に書き（下の 1、2）、実装する。
2. `DisplayStatsPanel` を作り、FR-DBG-01 の仕組みで一覧に現れ、定義に FPS、CPU、GPU の要素と 2 つのグラフがあることを確かめる。
3. Runtime.exe のメインループから `FrameStats` に値を入れ、`StatsSender` に渡す `StatsSample` の CPU / GPU 時間を `FrameStats` の値に替える。
4. C# の点の数のテストを書く（下の 3）。
5. UI テストを書く（下の 4）。再生は、ツールバーの再生（FR-TIME-02）を使う。
6. `Tests\RunTests.bat` を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/Core/FrameStatsTests.cpp
TEST_CASE("FrameStats reports FPS and frame times from known inputs")                // 1
{
    SDEngine::FrameStats stats(/*history_length=*/8);
    for (uint32_t frame = 0; frame < 8; ++frame)
    {
        stats.AddFrame({.cpu_milliseconds = 10.0f, .gpu_milliseconds = 8.0f});
    }
    CHECK(stats.GetCpuMilliseconds() == doctest::Approx(10.0f));
    CHECK(stats.GetGpuMilliseconds() == doctest::Approx(8.0f));
    CHECK(stats.GetFps() == doctest::Approx(100.0f));
}

TEST_CASE("FrameStats FPS is the inverse of the average CPU time over the history")       // 1b
{
    SDEngine::FrameStats stats(/*history_length=*/4);
    for (const float cpu : {5.0f, 15.0f, 5.0f, 15.0f})
    {
        stats.AddFrame({.cpu_milliseconds = cpu, .gpu_milliseconds = 0.0f});
    }
    CHECK(stats.GetFps() == doctest::Approx(100.0f));   // 平均 10 ms → 1000 / 10
    CHECK(SDEngine::FrameStats::kDefaultHistoryLength == 120);
}

TEST_CASE("FrameStats keeps the last N frames in order and does not allocate per frame")  // 2
{
    SDEngine::FrameStats stats(/*history_length=*/4);
    for (uint32_t frame = 1; frame <= 6; ++frame)
    {
        stats.AddFrame({.cpu_milliseconds = static_cast<float>(frame), .gpu_milliseconds = 0.0f});
    }
    const std::array<float, 4> expected = {3.0f, 4.0f, 5.0f, 6.0f};
    CHECK(std::ranges::equal(stats.GetCpuHistory(), expected));
    // NFR-11 の確保を数える仕組みができていれば、AddFrame の前後で確保の回数が増えないことも確かめる
}
```

```csharp
// Tests/Editor.Tests/Debugger/DisplayStatsViewModelTests.cs（3）
[Fact]
public void History_graph_has_as_many_points_as_the_history_length()
{
    var panel = DebuggerFixture.PanelFrom(TestData.Read("Debugger/debug_panel_display_stats.json"));
    var graph = panel.Widgets.OfType<LineGraphWidgetViewModel>().First();
    panel.ApplyValues(DebuggerFixture.ValuesWithHistory(graph.Length));
    Assert.Equal(graph.Length, graph.Points.Count);
}

// Tests/Editor.UiTests/Debugger/DisplayStatsTests.cs（4）
[Fact]
public void Stats_text_changes_at_least_twice_in_one_second_while_playing()
{
    var debugger = this.app.OpenRenderingDebugger("Display Stats");
    Assert.NotNull(debugger.FindValue("FPS"));
    Assert.NotNull(debugger.FindValue("CPU"));
    Assert.NotNull(debugger.FindValue("GPU"));
    this.app.Toolbar.Play();
    var changes = debugger.CountTextChanges("FPS", TimeSpan.FromSeconds(1));   // 短い間隔で読み続けて数える
    Assert.True(changes >= 2, $"changes = {changes}");
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 3 の共有のテスト用データは、FR-DBG-01 と同じく C++ のテストの出力から作る。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 値の取得の単体テスト | `FrameStatsTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| 2. 要素の存在と、1 秒に 2 回以上の変化 | `DisplayStatsTests`（FlaUI。GPU と Debug Layer を有効にしたランタイムとつなぐ。D-TST-10。GPU が無いときは理由付きの SKIP。L2） | `Build/test-results.txt` の UI 自動化の行。デスクトップが無くて SKIP のときは、その理由の行 |
| 3. グラフの点の数 = 履歴の長さ | `DisplayStatsViewModelTests` | `Build/test-results.txt` の「L1 C# unit tests」の行 |

### 先に要るもの

- 「パスごとの PIX マーカーとタイムスタンプ」（FR-RG-05。02）: `GpuTimer` のフレームの最初と最後のタイムスタンプ（`BeginFrame` / `EndFrame`、`GetFrameMilliseconds()`）。
- 「フレームリソースとメモリ確保」（FR-RHI-03。02）: メインループのフレームの区切り（`FrameResources`）。
- 「Rendering Debugger の登録の仕組み」（FR-DBG-01。03）: `SDENGINE_DEBUG_PANEL`、`LineGraph` の ViewModel。
- 「編集結果とランタイム応答のやり取り」（FR-EDT-03。03）: `StatsSender`、`StatsSample`、`StatsHandler`（ステータスバーへのつなぎ）。
- 「再生と停止」（FR-TIME-02。03）: UI テストの再生。

### 実装で確かめること

- UI テストで、`--null-render` でなく GPU を使うランタイムを起動できるか（GPU 時間が要るため。D-TST-10 で許されている）。`RunTests.bat` の中でランタイムのウィンドウが Scene View に埋め込まれた状態で動くこと。
- 1 秒に 2 回以上の変化は、10 Hz の送信で十分に満たす見込み。FPS の表示の丸め（小数の桁）で、値が同じ文字になって変化が数えられないことが無いか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 履歴の長さは 120 フレーム（60 fps で 2 秒）。
2. FPS は、履歴の CPU 時間の平均の逆数（1000 / 平均ミリ秒）。
3. CPU 時間は、メインループの 1 回（フレームの初めから Present を呼び終えるまで）。
4. （2026-11-23）GPU 時間は、02 の FR-RG-05 の `GpuTimer` が取るフレームの最初と最後のタイムスタンプの差（`GetFrameMilliseconds()`）。パスごとの値の合計ではない。

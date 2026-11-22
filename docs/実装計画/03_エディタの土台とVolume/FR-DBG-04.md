# FR-DBG-04 Render Graph Viewer

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、3.1 節の D-DBG-04、3.3 節の Q-DBG-01、Q-DBG-02、S-07 の図と注）、[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) の Render Graph 情報のデバッガ連携（FR-RG-06）、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。FR-RG-06 が出すグラフの情報を、FR-DBG-01 の仕組みの「Render Graph」パネル（FR-DBG-03 と同じパネル）に、Render Graph 用の行列表示（Q-DBG-01）として出す。この要件は C# の受け手の側（`RenderGraphSnapshotModel`、`RenderGraphViewerViewModel`、`RenderGraphPassRow`、`RenderGraphResourceRow`、画面）と、手で書いた共有のテスト用データ `Tests/Data/Debugger/render_graph_snapshot.json` を作る。すぐあとの FR-RG-06 が、C++ の出力（`RenderGraphSnapshot`、`ToJson`）とランタイムからの送信を作り、手で書いたデータを C++ のテストの出力に置き換える。

**順番（D-PH-16）:** この要件と、すぐ後ろの Render Graph 情報のデバッガ連携（FR-RG-06）は互いに依存する（表示する側と、表示するデータを出す側）。表で隣り合わせ、続けて作り、受け入れ条件は 2 つがそろってから一緒に確かめる。この要件の番では、手で書いた共有のテスト用データで ViewModel テスト（受け入れ条件 2）を通す。受け入れ条件 1（FR-RG-06 の出力と一致）と 3（UI 自動化）は、FR-RG-06 がデータを C++ の出力に置き換え、ランタイムから送るようになってから、FR-RG-06 の受け入れ条件と一緒に確かめる。

**「Render Graph」パネルを作るのはこの要件。** D-PH-14 の並べ替えで、パスごとの GPU 時間（FR-DBG-03）はこの要件より後ろになった。そのため、FR-DBG-01 の仕組みに登録する C++ の `RenderGraphPanel`（RenderGraph に置く。FR-DBG-01 の決めたこと）はこの要件で作り、Render Graph Viewer のウィジェット（`RenderGraphMatrix`）だけを持たせる。パスの時間の表（S-07 の Pass timings）は FR-DBG-03 で同じパネルに足す。

### 受け入れ条件（仕様書のまま）

1. FR-RG-06 の出力（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md)）と表示が一致する。
2. ViewModel テスト: Live / Paused の切り替えで更新が止まること、カリングされたパスの表示切替、パスの絞り込みを、行の集合で確かめる。
3. UI 自動化（FlaUI）は、行数とパス名の一致だけを見る。

要件の本文: リソースとパスの表、読み書きの種類（R / W / RW）、生存区間、カリングされたパスの表示切替、パスの絞り込み、選んだパスの詳細（種類、読み書き、キュー）。Live / Paused を切り替えられる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/RenderGraphPanel.cpp` | `RenderGraphPanel` | 「Render Graph」パネル。`SDENGINE_DEBUG_PANEL` で登録し、`RenderGraphMatrix` のウィジェットを 1 つ持つ。中身のグラフの情報は FR-RG-06 の `RenderGraphSnapshot` イベントで届く（パネルの値では送らない） |
| Editor.Core | `Debugger/RenderGraphSnapshotModel.cs` | `SDEngine.Editor.Core.Debugger.RenderGraphSnapshotModel` | スナップショットの JSON（`passes`、`resources`、`accesses` の 3 つの配列。FR-RG-06 の決めたことの 2）を読む。`Parse(string json)` |
| Editor.Core | `Debugger/RenderGraphViewerViewModel.cs` | `SDEngine.Editor.Core.Debugger.RenderGraphViewerViewModel` | `Apply(RenderGraphSnapshotModel)`、`Passes`（パスの行）、`Resources`（リソースの行）、`Cell(resource, pass)`（読み書き: なし / R / W / RW）、`ShowCulled`（初めは ON。S-07 の図のとおり）、`PassFilter`（パス名に絞り込みの文字を含むパスを、大文字と小文字を区別せずに残す）、`SelectedPass`、`IsLive`。`IsLive` が変わったら `LiveChanged` を出す（`SetRenderGraphLive` の送信につなぐのは FR-RG-06） |
| Editor.Core | `Debugger/RenderGraphViewerViewModel.cs`（同上） | `RenderGraphPassRow` | `Name`、`IsCulled`、`Kind`（種類）、`Queue`、`Reads`、`Writes`。選んだときの詳細（S-07 の Selected pass）に使う |
| テスト用データ | `Tests/Data/Debugger/render_graph_snapshot.json` | — | 手で書く（D-TST-09）。FR-RG-06 のテストのグラフと同じ形（GBuffer → Lighting → Output と、出力を使わない Unused。リソース名は `GBufferAlbedo`、`LightingResult`、`Output`。FR-RG-06 の決めたことの 5）で、カリングされたパスと読み書きの 3 種類（R、W、RW。JSON では `"R"`、`"W"`、`"RW"`）を入れる。FR-RG-06 で C++ のテストの出力に置き換え、以後は手で直さない |
| Editor.Core | `Debugger/RenderGraphResourceRow.cs` | `RenderGraphResourceRow` | `Name`、パスごとの読み書き、生存区間（最初に書くパスから最後に読むパスまで。S-07 の注） |
| Editor.Core | `Debugger/DebugWidgetViewModelFactory.cs`（足す） | `RenderGraphMatrix` の種類 | FR-DBG-01 の組み立てで、`RenderGraphMatrix` のウィジェットからこの ViewModel を作る |
| Editor | `Debugger/RenderGraphViewer.xaml` | — | S-07 の行列（行がリソース、列がパス）、`[Filter passes]`、`[x] Show culled`、Live / Paused、下の段に選んだパスの詳細 |
| ランタイム | この要件では作らない | — | 送信（構成が変わったときと Paused にしたとき。Q-DBG-02）、`RenderGraphSnapshot` と `SetRenderGraphLive` のメッセージ、`LiveChanged` を `SetRenderGraphLive` につなぐことは、すぐあとの FR-RG-06 で作る |

- Paused の間は、届いたグラフの情報を表に当てない（表を止める）。Live に戻したら、最新のものを当てる。
- 受け入れ条件の「行」は、ViewModel のパスの行（パスごとの 1 行。`Passes`。詳細とパスの時間の表に使う）として確かめる（D-DBG-06）。画面の行列は S-07 の図のとおり、行がリソース、列がパス。
- 絞り込みと Show culled は、パスの行の集合を変える。行列の列も、同じ集合に合わせる。

### 手順

1. 共有のテスト用データ `render_graph_snapshot.json` を手で書く。カリングされたパスと、読み書きの 3 種類（R、W、RW）を入れ、項目の名前は FR-RG-06 の決めたことの 2 に合わせる。
2. `RenderGraphSnapshotModel` と `RenderGraphViewerViewModel` のテストを、そのデータから先に書き（下の 1〜4）、実装する。
3. ウィジェットの組み立てにつなぎ、`RenderGraphViewer.xaml` を作る。
4. UI テストを書く（下の 5）。実際のランタイムの出力で回すのは、すぐあとの FR-RG-06 の番（D-PH-16）。
5. `Tests\RunTests.bat` を回し、ViewModel テスト（下の 1〜4）を確かめる。FR-RG-06 を作ったあと、データを置き換えた状態で 1〜5 をもう一度回し、受け入れ条件 1 と 3 を確かめる。

### テストコード

```csharp
// Tests/Editor.Tests/Debugger/RenderGraphViewerViewModelTests.cs
public class RenderGraphViewerViewModelTests
{
    private static RenderGraphViewerViewModel FromSharedSnapshot() =>
        RenderGraphViewerFixture.Create(TestData.Read("Debugger/render_graph_snapshot.json"));   // 初めは手書き。FR-RG-06 で C++ の出力に置き換える

    [Fact]   // 1（受け入れ条件 1）
    public void Rows_and_access_kinds_match_the_render_graph_output()
    {
        var viewer = FromSharedSnapshot();
        var expected = RenderGraphFixture.ExpectedFrom("Debugger/render_graph_snapshot.json");
        Assert.Equal(expected.PassNames, viewer.Passes.Select(pass => pass.Name));
        Assert.Equal(expected.Access("GBufferAlbedo", "Lighting"), viewer.Cell("GBufferAlbedo", "Lighting"));   // R / W / RW
    }

    [Fact]   // 2
    public void Paused_viewer_ignores_new_snapshots_until_live_again()
    {
        var viewer = FromSharedSnapshot();
        var before = viewer.Passes.Select(pass => pass.Name).ToList();
        viewer.IsLive = false;
        viewer.Apply(RenderGraphFixture.SnapshotWithExtraPass("Post"));
        Assert.Equal(before, viewer.Passes.Select(pass => pass.Name));
        viewer.IsLive = true;
        Assert.Contains("Post", viewer.Passes.Select(pass => pass.Name));
    }

    [Fact]   // 3
    public void Show_culled_is_on_at_first_and_toggles_the_culled_pass_rows()
    {
        var viewer = FromSharedSnapshot();
        Assert.True(viewer.ShowCulled);
        Assert.Contains(viewer.Passes, pass => pass.IsCulled);
        viewer.ShowCulled = false;
        Assert.DoesNotContain(viewer.Passes, pass => pass.IsCulled);
    }

    [Fact]   // 4
    public void Pass_filter_keeps_passes_whose_name_contains_the_text_ignoring_case()
    {
        var viewer = FromSharedSnapshot();
        viewer.PassFilter = "LIGHT";
        Assert.All(viewer.Passes, pass => Assert.Contains("light", pass.Name, StringComparison.OrdinalIgnoreCase));
        Assert.NotEmpty(viewer.Passes);
    }
}

// Tests/Editor.UiTests/Debugger/RenderGraphViewerTests.cs（5。受け入れ条件 3）
[Fact]
public void Viewer_shows_as_many_rows_and_the_same_pass_names_as_the_runtime_graph()
{
    var viewer = this.app.OpenRenderingDebugger("Render Graph");
    var runtimePasses = this.app.Runtime.ReadLoggedRenderGraphPassNames();   // FR-RG-06 の送信のログの 1 行から読む
    Assert.Equal(runtimePasses, viewer.PassNames());
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. FR-RG-06 の出力と一致 | 上の 1 を、FR-RG-06 が C++ のテストの出力に置き換えた共有データで回す（FR-RG-06 の番で一緒に確かめる。D-PH-16） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 2. Live / Paused、Show culled、絞り込み | 上の 2〜4（この要件の番で、手で書いたデータで確かめ、FR-RG-06 の番でもう一度回す） | 同上 |
| 3. 行数とパス名（UI 自動化） | 上の 5（FlaUI。GPU と Debug Layer を有効にしたランタイムとつなぐ。D-TST-10。GPU が無いときは理由付きの SKIP。L2。FR-RG-06 の番で、FR-RG-06 の受け入れ条件 3 と一緒に確かめる。D-PH-16） | `Build/test-results.txt` の UI 自動化の行。SKIP のときは理由の行 |

### 先に要るもの

- 「Rendering Debugger の登録の仕組み」（FR-DBG-01。03）: `SDENGINE_DEBUG_PANEL`、ウィジェットの組み立て。
- 「Render Graph のパス登録」（FR-RG-01）と「不要パスのカリング」（FR-RG-03）（02）: `RenderGraphPanel` を RenderGraph に置くため、カリングされたパスの表示のため。
- 「Render Graph 情報のデバッガ連携」（FR-RG-06）とは互いに依存する組（D-PH-16）。表ですぐ後ろにあり、受け入れ条件 1 と 3 は FR-RG-06 の番で一緒に確かめる。

### 実装で確かめること

- 行列の表示（WPF の DataGrid か、自前の Grid か）で、パスが数十、リソースが数十になっても固まらないか。
- Paused にしたときにランタイムが送る最新のグラフの情報と、表に止めた内容のどちらを出すか。仕様書は「Paused にしたときに取る」（Q-DBG-02）なので、Paused にした直後に届いた 1 回分だけ当てて止める形で作る。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件の「行」は、ViewModel のパスの行（パスごとの 1 行）でテストし、行列の表示は S-07 の図のとおり、行がリソース、列がパスのままにする（D-DBG-06 と同じ）。
2. 絞り込みは、パス名に絞り込みの文字を含むものを、大文字と小文字を区別せずに残す。
3. Show culled の初めの値は、S-07 の図のとおり ON。
4. FR-RG-06 との順番は D-PH-16 で決める: C# の受け手の側と手で書いた共有データはこの要件で作り、FR-RG-06 が C++ の出力と送信を作ってデータを置き換える。受け入れ条件 1 と 3 は、FR-RG-06 の番で一緒に確かめる。
5. （2026-11-23）共有のテスト用データのリソース名は、FR-RG-06 のテストのグラフと同じ `GBufferAlbedo`、`LightingResult`、`Output` にそろえる（前のテストの `GBuffer0` は取りやめた）。

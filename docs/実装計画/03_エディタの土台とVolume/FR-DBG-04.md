# FR-DBG-04 Render Graph Viewer

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、3.1 節の D-DBG-04、3.3 節の Q-DBG-01、Q-DBG-02、S-07 の図と注）、[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) の Render Graph 情報のデバッガ連携（FR-RG-06）、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。FR-RG-06 が出すグラフの情報を、FR-DBG-01 の仕組みの「Render Graph」パネル（FR-DBG-03 と同じパネル）に、Render Graph 用の行列表示（Q-DBG-01）として出す。FR-RG-06 の作業の計画は、`RenderGraphSnapshot`（C++）、`ToJson`、共有のテスト用データ `Tests/Data/Debugger/render_graph_snapshot.json`、C# の `RenderGraphSnapshotModel` と、パスの行と名前までの `RenderGraphViewerViewModel`、`RenderGraphPassRow`、ランタイムの送信（構成が変わったときと Paused にしたとき）を作る。ここでは、その ViewModel に、絞り込み、Live / Paused、カリングの表示切替、リソースの行列、選んだパスの詳細を足す。

### 受け入れ条件（仕様書のまま）

1. FR-RG-06 の出力（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md)）と表示が一致する。
2. ViewModel テスト: Live / Paused の切り替えで更新が止まること、カリングされたパスの表示切替、パスの絞り込みを、行の集合で確かめる。
3. UI 自動化（FlaUI）は、行数とパス名の一致だけを見る。

要件の本文: リソースとパスの表、読み書きの種類（R / W / RW）、生存区間、カリングされたパスの表示切替、パスの絞り込み、選んだパスの詳細（種類、読み書き、キュー）。Live / Paused を切り替えられる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Debugger/RenderGraphViewerViewModel.cs`（FR-RG-06 で作るものに足す） | `SDEngine.Editor.Core.Debugger.RenderGraphViewerViewModel` | 足すもの: `Resources`（リソースの行）、`Cell(resource, pass)`（読み書き: なし / R / W / RW）、`ShowCulled`、`PassFilter`、`SelectedPass`、`IsLive`。`IsLive` を変えたら `SetRenderGraphLive` を送る |
| Editor.Core | `Debugger/RenderGraphViewerViewModel.cs`（同上） | `RenderGraphPassRow` | 足すもの: `IsCulled`、`Kind`（種類）、`Queue`、`Reads`、`Writes`。選んだときの詳細（S-07 の Selected pass）に使う |
| Editor.Core | `Debugger/RenderGraphResourceRow.cs` | `RenderGraphResourceRow` | `Name`、パスごとの読み書き、生存区間（最初に書くパスから最後に読むパスまで。S-07 の注） |
| Editor.Core | `Debugger/DebugWidgetViewModelFactory.cs`（足す） | `RenderGraphMatrix` の種類 | FR-DBG-01 の組み立てで、`RenderGraphMatrix` のウィジェットからこの ViewModel を作る |
| Editor | `Panels/RenderingDebugger/RenderGraphViewer.xaml` | — | S-07 の行列（行がリソース、列がパス）、`[Filter passes]`、`[x] Show culled`、Live / Paused、下の段に選んだパスの詳細 |
| ランタイム | FR-RG-06 で作る送信（新しくは作らない） | — | グラフの構成が変わったときと、Paused にしたときに送る（Q-DBG-02）。Live / Paused は `SetRenderGraphLive` で伝える |

- Paused の間は、届いたグラフの情報を表に当てない（表を止める）。Live に戻したら、最新のものを当てる。
- 絞り込みと Show culled は、パスの行の集合を変える。行列の列も、同じ集合に合わせる。

### 手順

1. FR-RG-06 の共有のテスト用データ（`render_graph_snapshot.json`。C++ のテストの出力で、手で直さない）に、カリングされたパスと、読み書きの 3 種類（R、W、RW）が入っていることを確かめる。足りなければ、FR-RG-06 のテストのグラフに足す。
2. `RenderGraphViewerViewModel` に足す機能のテストを、そのデータから先に書き（下の 1〜4）、実装する。
3. ウィジェットの組み立てにつなぎ、`RenderGraphViewer.xaml` を作る。
4. UI テストを書く（下の 5）。
5. `Tests\RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Debugger/RenderGraphViewerViewModelTests.cs
public class RenderGraphViewerViewModelTests
{
    private static RenderGraphViewerViewModel FromSharedSnapshot() =>
        RenderGraphViewerFixture.Create(TestData.Read("Debugger/render_graph_snapshot.json"));   // FR-RG-06 の出力

    [Fact]   // 1（受け入れ条件 1）
    public void Rows_and_access_kinds_match_the_render_graph_output()
    {
        var viewer = FromSharedSnapshot();
        var expected = RenderGraphFixture.ExpectedFrom("Debugger/render_graph_snapshot.json");
        Assert.Equal(expected.PassNames, viewer.Passes.Select(pass => pass.Name));
        Assert.Equal(expected.Access("GBuffer0", "Lighting"), viewer.Cell("GBuffer0", "Lighting"));   // R / W / RW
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
    public void Show_culled_toggles_the_culled_pass_rows() { }

    [Fact]   // 4
    public void Pass_filter_narrows_the_pass_rows() { }
}

// Tests/Editor.UiTests/Debugger/RenderGraphViewerTests.cs（5。受け入れ条件 3）
[Fact]
public void Viewer_shows_as_many_rows_and_the_same_pass_names_as_the_runtime_graph()
{
    var viewer = this.app.OpenRenderingDebugger("Render Graph");
    var runtimePasses = this.app.Runtime.QueryRenderGraphPassNames();   // 問い合わせの方法は FR-RG-06 に合わせる
    Assert.Equal(runtimePasses, viewer.PassNames());
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. FR-RG-06 の出力と一致 | 上の 1（FR-RG-06 の C++ のテストが書き出した共有データから作る） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 2. Live / Paused、Show culled、絞り込み | 上の 2〜4 | 同上 |
| 3. 行数とパス名（UI 自動化） | 上の 5（FlaUI。GPU を使うランタイムとつなぐ。L2） | `Build/test-results.txt` の UI 自動化の行。SKIP のときは理由の行 |

### 実装で確かめること

- 行列の表示（WPF の DataGrid か、自前の Grid か）で、パスが数十、リソースが数十になっても固まらないか。
- Paused にしたときにランタイムが送る最新のグラフの情報と、表に止めた内容のどちらを出すか。仕様書は「Paused にしたときに取る」（Q-DBG-02）なので、Paused にした直後に届いた 1 回分だけ当てて止める形で作る。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **受け入れ条件の「行」が何を指すか。** S-07 の図は「行がリソース、列がパス」だが、受け入れ条件 2、3 と FR-RG-06 の受け入れ条件は「行の集合」「行数とパス名」と書き、行をパスとして読める（FR-RG-06 の作業の計画も、行をパスとして書いている）。案: ViewModel のパスの行（パスごとの 1 行。詳細とパスの時間の表に使う）でテストし、行列の表示は図のとおり、行がリソース、列がパスのままにする。
2. **絞り込みの当て方。** 案: パス名に絞り込みの文字を含むものを、大文字と小文字を区別せずに残す。
3. **Show culled の初めの値。** 案: S-07 の図のとおり ON。

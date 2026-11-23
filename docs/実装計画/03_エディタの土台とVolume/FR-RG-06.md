# FR-RG-06 Render Graph 情報のデバッガ連携

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2）、§3.2 の決定（D-DBG-04、Q-DBG-01、Q-DBG-02）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（メッセージの一覧の初版は notes C §3。N-21-01）、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、D-ENG-52（ランタイム側の通信は `Runtime/EditorLink/`）、D-TST-09（共有のテスト用データは `Tests/Data/<機能>/`）、D-TST-10、規約から作った。02 の Render Graph（FR-RG-01〜05）と、FR-EDT-01 のメッセージの上に作る。

**順番（D-PH-16）:** この要件と、すぐ前の Render Graph Viewer（FR-DBG-04）は互いに依存する。表で隣り合わせ、続けて作り、受け入れ条件は 2 つがそろってから一緒に確かめる。受け手の C# の側（`RenderGraphSnapshotModel`、`RenderGraphViewerViewModel`、`RenderGraphPassRow`、画面）と、手で書いた共有のテスト用データは FR-DBG-04 で作る。ここでは C++ の出力（スナップショットと JSON）とランタイムからの送信を作り、共有のテスト用データを C++ のテストの出力に置き換えて、両側をつなぐ。この要件の番で、FR-DBG-04 の受け入れ条件 1 と 3 も一緒に確かめる。

### 受け入れ条件（仕様書のまま）

1. 出力内容を CPU テストで確かめる。
2. Render Graph Viewer（S-07）の ViewModel の行数とパス名が、Render Graph の出力と一致する（ViewModel テスト）。
3. 画面に出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。部品の有無、名前、並びを確かめ、画素は比べない）で確かめる（Render Graph Viewer FR-DBG-04 と同じテスト）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/RenderGraphSnapshot.h/.cpp` | `SDEngine::RenderGraph::RenderGraphSnapshot`、`PassInfo`、`ResourceInfo`、`AccessInfo`、`AccessKind` | グラフの情報: パス（名前、実行順、キュー、カリングの有無）、リソース（名前、生存区間の最初と最後のパス）、アクセス（パス、リソース、`AccessKind`）（11_RenderGraph §2 の FR-RG-06 の本文の 6 つ）。`AccessKind` は表示用の `enum class`（`Read`、`Write`、`ReadWrite`）で、02 の FR-RG-02 の `Access`（`ShaderRead`、`RenderTarget`、`DepthRead` など。バリアに使う使い方）とは別の型。1 つのパスが同じリソースに `Read` だけなら `Read`、`Write` だけなら `Write`、両方を宣言したときと、`Access::UnorderedAccess` で書いたときは `ReadWrite` にする |
| RenderGraph | `RenderGraph/QueueType.h` | `SDEngine::RenderGraph::QueueType` | `enum class`。今は `Graphics` だけ（02 にキューの型は無いので、ここで足す）。すべてのパスは `Graphics`。`Compute` は Async Compute（FR-RG-08）で足す |
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp`（足す） | `CaptureSnapshot()`、`GetStructureHash()` | コンパイル（`Compile()`。CPU だけ。FR-RG-01）のあとに、カリングされたパスも含めてスナップショットを作る（D-DBG-04: カリングされたパスも表示できる）。リソースの名前は、FR-RG-01 の `Create(name, desc)` と `ImportTexture(name, desc)` で付けた名前（D-ENG-69）。生存区間は FR-RG-04 の `ComputeLifetimes()` の結果。`GetStructureHash()` はパスとアクセスの並びから毎フレーム求める値で、ヒープを確保しない（D-ENG-37） |
| RenderGraph | `RenderGraph/RenderGraphSnapshotJson.h/.cpp` | `SDEngine::RenderGraph::ToJson(const RenderGraphSnapshot&)` | `RenderGraphSnapshot` のイベントの本文にする JSON。`passes`、`resources`、`accesses` の 3 つの配列だけを持つ（下の「決めたこと」の 2） |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `RenderGraphSnapshot`（evt）、`SetRenderGraphLive`（cmd） | notes C §3.4、§3.6 の名前。送るのは、グラフの構成が変わったときと Paused にしたとき（Q-DBG-02） |
| EditorLink | `Runtime/EditorLink/RenderGraphSnapshotSender.h/.cpp` | `RenderGraphSnapshotSender` | 毎フレーム `GetStructureHash()` を前のフレームと比べ、変わったときだけ `CaptureSnapshot()` して送る。`SetRenderGraphLive` で Paused にしたときも 1 回送る。ビューアは Paused 中の情報を保持し、Live に戻したときに最新のものを当てる。送ったときに、パス名の並びをログに 1 行書く（UI 自動化で使う） |
| Editor.Core | `Debugger/RenderGraphSnapshotModel.cs`、`Debugger/RenderGraphViewerViewModel.cs`（FR-DBG-04 で作ったもの） | — | 新しくは作らない。C++ の JSON と項目の名前が合わなければ、ここで合わせる。FR-DBG-04 の `LiveChanged` を `SetRenderGraphLive` の送信につなぐ |

- スナップショットを作るのは構成が変わったときだけなので、そのときの確保は定常状態に入らない（D-ENG-37）。
- RenderGraph は Scene とエディタを見ない。EditorLink がスナップショットを取り出してエディタに送る（[cpp-runtime](../../rules/cpp-runtime.md) の依存の向き、D-ENG-52）。
- リソースの形式や大きさは、ここでは JSON に入れない。FR-DBG-04 の詳細の表示で足りないものが見つかったら、そのときに足す。

### 手順

1. `RenderGraphSnapshot` と `CaptureSnapshot()` を作る。3 パス ＋ 出力を使わないダミーのパス（FR-RG-03 のカリングのテストと同じ形）のグラフで、カリングされたパスと、読み書きの 3 種類（R、W、RW）が入るようにし、中身のテストを先に書く（下の 1）。
2. `ToJson` を作り、そのグラフの JSON を共有のテスト用データ `Tests/Data/Debugger/render_graph_snapshot.json`（D-TST-09）と比べるテストを書く。FR-DBG-04 が手で書いたファイルを C++ の出力で置き換え（以後は手で直さない）、FR-DBG-04 の ViewModel テスト（FR-DBG-04 の受け入れ条件 1、2）も通ることを確かめる。
3. `GetStructureHash()` を作り、同じグラフなら同じ値、パスを 1 つ足すと変わるテストを書く。
4. メッセージを足し、EditorLink から送る。
5. 同じ JSON から作った ViewModel の行数とパス名のテストを書く（下の 2）。
6. FR-DBG-04 の UI 自動化のテスト（`RenderGraphViewerTests`）を、実際のランタイムの出力で回す。ランタイムのパス名は、手順 4 のログの 1 行から読む（新しい問い合わせのメッセージは作らない）。描いた結果を確かめるテストなので、Runtime.exe は GPU と Debug Layer を有効にして起動する（D-TST-10）。
7. `Tests\RunTests.bat` を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderGraph/RenderGraphSnapshotTests.cpp（受け入れ条件 1）
TEST_CASE("the snapshot lists passes, resources, accesses, lifetimes, culling and queues")
{
    SDEngine::RenderGraph::RenderGraph graph;  // デバイスを使わない（02 の FR-RG-01 の決めたこと）
    // GBuffer → Lighting → Output と、出力を使わない Unused。GBuffer が GBufferAlbedo を Create して Write、
    // Lighting が GBufferAlbedo を Read し、LightingResult を Create して Write、
    // Output が LightingResult を Read と Write（UnorderedAccess）で使い、ImportTexture("Output", 記述子) に Write（根）
    BuildThreePassGraphWithUnusedPass(graph);
    graph.Compile();

    const auto snapshot = graph.CaptureSnapshot();
    REQUIRE(snapshot.passes.size() == 4);
    CHECK(PassNames(snapshot) == std::vector<std::string>{"GBuffer", "Lighting", "Output", "Unused"});
    CHECK(FindPass(snapshot, "Unused").culled);
    CHECK(FindPass(snapshot, "Lighting").queue == SDEngine::RenderGraph::QueueType::Graphics);
    const auto& albedo = FindResource(snapshot, "GBufferAlbedo");
    CHECK(albedo.first_pass == "GBuffer");
    CHECK(albedo.last_pass == "Lighting");
    CHECK(FindAccess(snapshot, "Lighting", "GBufferAlbedo") == SDEngine::RenderGraph::AccessKind::Read);
    CHECK(FindAccess(snapshot, "GBuffer", "GBufferAlbedo") == SDEngine::RenderGraph::AccessKind::Write);
    CHECK(FindAccess(snapshot, "Output", "LightingResult") == SDEngine::RenderGraph::AccessKind::ReadWrite);
}

TEST_CASE("the snapshot JSON has only passes, resources and accesses and equals the shared test data")
{
    // 上のグラフの ToJson のトップの鍵が passes、resources、accesses の 3 つだけで、
    // Tests/Data/Debugger/render_graph_snapshot.json と一致する（C# の ViewModel テストと同じファイル）
}

TEST_CASE("the structure hash changes only when the graph structure changes")
{
    // 同じグラフを 2 回組むと同じ値。パスを 1 つ足すと違う値
}
```

```csharp
// Tests/Editor.Tests/Debugger/RenderGraphViewerViewModelTests.cs（受け入れ条件 2。FR-DBG-04 のテストに足す）
[Fact]
public void Rows_MatchPassesOfTheRenderGraphOutput()
{
    var snapshot = RenderGraphSnapshotModel.Parse(TestData.Read("Debugger/render_graph_snapshot.json"));
    var viewModel = new RenderGraphViewerViewModel();
    viewModel.Apply(snapshot);
    Assert.Equal(snapshot.Passes.Count, viewModel.Passes.Count);
    Assert.Equal(snapshot.Passes.Select(p => p.Name), viewModel.Passes.Select(r => r.Name));
}
```

- C++ のテストが書く JSON と、C# のテストが読む JSON を同じファイルにして、「Render Graph の出力」と「ViewModel」を結ぶ。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 出力内容の CPU テスト | `RenderGraphSnapshotTests` | doctest の結果（`Build/test-log.txt`） |
| 2. ViewModel の行数とパス名 | `RenderGraphViewerViewModelTests` | xUnit の結果（`Build/test-log.txt`） |
| 3. 画面に出ること（UI 自動化） | Render Graph Viewer（FR-DBG-04）の `RenderGraphViewerTests` を、この要件の送信で回す（GPU と Debug Layer を有効にしたランタイム。D-TST-10） | `Build/test-results.txt` の UI 自動化の行。GPU が無いときは理由付きの SKIP の行 |
| Debug Layer のエラーと警告が 0 | 手順 6 の Runtime.exe（`--debug-layer`）。スナップショットのテストはデバイスを使わない | `Build/test-results.txt` の UI 自動化の行と `Build/test-log.txt` |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- 02 で作った Render Graph の内部の表から、生存区間とアクセスの種類をそのまま取り出せるか。取り出せなければ、コンパイルのときに記録する。
- `GetStructureHash()` を毎フレーム求める時間（パスが数十のとき）。
- FR-DBG-04 が手で書いたテスト用データと、C++ の JSON の項目の名前が一致するか（手順 2）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件 3（UI 自動化）は、Render Graph Viewer（FR-DBG-04）と互いに依存する組として（D-PH-16）、この要件の番で、FR-DBG-04 の UI 自動化のテストを実際のランタイムの出力で回して、FR-DBG-04 の受け入れ条件 3 と一緒に確かめる（おすすめの「後で確かめる」は取りやめた）。
2. スナップショットの JSON は、仕様書の 6 つ（パス、リソース、アクセスの種類、生存区間、カリングの有無、キュー）だけを、`passes`、`resources`、`accesses` の 3 つの配列で持つ。リソースの形式や大きさは入れず、FR-DBG-04 の詳細の表示で足りないものはそのときに足す。
3. （2026-11-23）アクセスの種類（R / W / RW）は、02 の `Access`（バリアのための使い方）とは別の表示用の `AccessKind`（`Read`、`Write`、`ReadWrite`）にし、`Access` から求める（表の規則）。JSON には `"R"`、`"W"`、`"RW"` の文字で書く。
4. （2026-11-23）キューの型 `QueueType` は 02 に無いので、この要件で `Graphics` だけの形で足す（`Compute` は FR-RG-08）。
5. （2026-11-23）スナップショットのテストは、02 の形（デバイスを持たない `RenderGraph`、`Compile()` は値を返さない）に合わせ、デバイスを使わない CPU テストにする。共有のテスト用データのリソース名は `GBufferAlbedo`、`LightingResult`（Render Graph Viewer FR-DBG-04 のテストも同じ名前を使う）。

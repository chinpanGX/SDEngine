# FR-RG-06 Render Graph 情報のデバッガ連携

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2）、§3.2 の決定（D-DBG-04、Q-DBG-01、Q-DBG-02）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（メッセージの一覧の初版は notes C §3。N-21-01）、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、規約から作った。02 の Render Graph（FR-RG-01〜05）と、FR-EDT-01 のメッセージの上に作る。受け手の画面は Render Graph Viewer（FR-DBG-04）。

### 受け入れ条件（仕様書のまま）

1. 出力内容を CPU テストで確かめる。
2. Render Graph Viewer（S-07）の ViewModel の行数とパス名が、Render Graph の出力と一致する（ViewModel テスト）。
3. 画面に出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。部品の有無、名前、並びを確かめ、画素は比べない）で確かめる（Render Graph Viewer FR-DBG-04 と同じテスト）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/RenderGraphSnapshot.h/.cpp` | `SDEngine::RenderGraph::RenderGraphSnapshot`、`PassInfo`、`ResourceInfo`、`AccessInfo` | グラフの情報: パス（名前、実行順、キュー、カリングの有無）、リソース（名前、トランジェントか外から渡されたものか、生存区間の最初と最後のパス）、アクセス（パス、リソース、R / W / RW）（11_RenderGraph §2 の FR-RG-06 の本文） |
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp`（足す） | `CaptureSnapshot()`、`GetStructureHash()` | コンパイルのあとに、カリングされたパスも含めてスナップショットを作る（D-DBG-04: カリングされたパスも表示できる）。`GetStructureHash()` はパスとアクセスの並びから毎フレーム求める値で、ヒープを確保しない（D-ENG-37） |
| RenderGraph | `RenderGraph/RenderGraphSnapshotJson.h/.cpp` | `SDEngine::RenderGraph::ToJson(const RenderGraphSnapshot&)` | `RenderGraphSnapshot` のイベントの本文にする JSON |
| Core（メッセージ） | `Protocol/Messages.h`（足す） | `RenderGraphSnapshot`（evt）、`SetRenderGraphLive`（cmd） | notes C §3.4、§3.6 の名前。送るのは、グラフの構成が変わったときと Paused にしたとき（Q-DBG-02） |
| Runtime.exe | `EditorLink.cpp`（足す） | — | 毎フレーム `GetStructureHash()` を前のフレームと比べ、変わったときだけ `CaptureSnapshot()` して送る。Paused（`SetRenderGraphLive`）にしたときも 1 回送る |
| Editor.Core | `Debugger/RenderGraphSnapshotModel.cs` | `RenderGraphSnapshotModel` | イベントの本文を読む |
| Editor.Core | `Debugger/RenderGraphViewerViewModel.cs` | `RenderGraphViewerViewModel`、`RenderGraphPassRow` | パスの行（実行順）。ここでは行の集合とパス名まで。絞り込み、Live / Paused、カリングの表示切替は FR-DBG-04 で足す |

- スナップショットを作るのは構成が変わったときだけなので、そのときの確保は定常状態に入らない（D-ENG-37）。
- RenderGraph は Scene を見ない。Runtime.exe がスナップショットを取り出してエディタに送る（[cpp-runtime](../../rules/cpp-runtime.md) の依存の向き）。

### 手順

1. `RenderGraphSnapshot` と `CaptureSnapshot()` を作る。3 パス ＋ 出力を使わないダミーのパス（FR-RG-03 のカリングのテストと同じ形）のグラフで、中身のテストを先に書く（下の 1）。
2. `ToJson` を作り、そのグラフの JSON を共有のテスト用データ（置き場所は FR-EDT-01 の「確認したいこと」の 2）と比べるテストを書く。
3. `GetStructureHash()` を作り、同じグラフなら同じ値、パスを 1 つ足すと変わるテストを書く。
4. メッセージを足し、Runtime.exe から送る。
5. C# の `RenderGraphSnapshotModel` と `RenderGraphViewerViewModel` を作り、手順 2 と同じ JSON から作った ViewModel の行数とパス名のテストを書く（下の 2）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderGraph/RenderGraphSnapshotTests.cpp（受け入れ条件 1）
TEST_CASE("the snapshot lists passes, resources, accesses, lifetimes, culling and queues")
{
    auto device = CreateTestDevice();
    SDEngine::RenderGraph::RenderGraph graph(**device);
    BuildThreePassGraphWithUnusedPass(graph);  // GBuffer → Lighting → Output と、出力を使わない Unused
    REQUIRE(graph.Compile().has_value());

    const auto snapshot = graph.CaptureSnapshot();
    REQUIRE(snapshot.passes.size() == 4);
    CHECK(PassNames(snapshot) == std::vector<std::string>{"GBuffer", "Lighting", "Output", "Unused"});
    CHECK(FindPass(snapshot, "Unused").culled);
    CHECK(FindPass(snapshot, "Lighting").queue == SDEngine::RenderGraph::QueueType::Graphics);
    const auto& albedo = FindResource(snapshot, "GBufferAlbedo");
    CHECK(albedo.first_pass == "GBuffer");
    CHECK(albedo.last_pass == "Lighting");
    CHECK(FindAccess(snapshot, "Lighting", "GBufferAlbedo") == SDEngine::RenderGraph::Access::Read);
}

TEST_CASE("the snapshot JSON equals the shared test data used by the editor test")
{
    // 上のグラフの ToJson と Tests/Data のファイルが一致する（C# の ViewModel テストと同じファイル）
}
```

```csharp
// Tests/Editor.Tests/Debugger/RenderGraphViewerViewModelTests.cs（受け入れ条件 2）
[Fact]
public void Rows_MatchPassesOfTheRenderGraphOutput()
{
    var snapshot = RenderGraphSnapshotModel.Parse(TestData.Read("Debugger/render_graph_snapshot.json"));
    var viewModel = new RenderGraphViewerViewModel();
    viewModel.Apply(snapshot);
    Assert.Equal(snapshot.Passes.Count, viewModel.PassRows.Count);
    Assert.Equal(snapshot.Passes.Select(p => p.Name), viewModel.PassRows.Select(r => r.Name));
}
```

- C++ のテストが書く JSON と、C# のテストが読む JSON を同じファイルにして、「Render Graph の出力」と「ViewModel」を結ぶ。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 出力内容の CPU テスト | `RenderGraphSnapshotTests` | doctest の結果（`Build/test-log.txt`） |
| 2. ViewModel の行数とパス名 | `RenderGraphViewerViewModelTests` | xUnit の結果（`Build/test-log.txt`） |
| 3. 画面に出ること（UI 自動化） | Render Graph Viewer（FR-DBG-04）の UI 自動化のテストと同じ。「確認したいこと」の 1 | `Build/test-results.txt` の UI 自動化の行 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`（グラフを実行するテスト） | doctest の結果 |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- 02 で作った Render Graph の内部の表から、生存区間とアクセスの種類をそのまま取り出せるか。取り出せなければ、コンパイルのときに記録する。
- `GetStructureHash()` を毎フレーム求める時間（パスが数十のとき）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **受け入れ条件 3（UI 自動化）を、いつ確かめるか。** Render Graph Viewer の画面（FR-DBG-04）は、まとまりの表でこの要件より後にある。おすすめ: この要件では 1 と 2 までを作り、3 は FR-DBG-04 の UI 自動化のテストで一緒に確かめる。それまでは状態を「実装済み・未検証」にして、補足に理由を書く。
2. **スナップショットの JSON の項目。** 仕様書はパス、リソース、アクセスの種類、生存区間、カリングの有無、キューを挙げるが、項目の名前と形（リソースの形式や大きさを含めるか）は決まっていない。おすすめ: 上の 6 つだけを、`passes`、`resources`、`accesses` の 3 つの配列で持つ。FR-DBG-04 の詳細の表示で足りないものは、そのときに足す。

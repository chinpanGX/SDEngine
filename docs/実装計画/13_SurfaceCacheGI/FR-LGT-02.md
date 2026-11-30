# FR-LGT-02 Realtime GI の状態パネル

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2 とその注、§4 の S-13）、[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) の S-14 の注（Reset Cache のボタンのウィジェット）、D-GI-09、D-EDT-16、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[csharp-editor](../../rules/csharp-editor.md)、[coding-style](../../rules/coding-style.md) から作った。ウィンドウと ViewModel の置き場所は「Lighting ウィンドウの Environment」（FR-LGT-01。`LightingViewModel`、`LightingPanel`）、値の元は「GI デバッグパネル」（FR-DBG-11。`SurfaceCacheDebugPanel`、`SurfaceCacheStatistics`）、Renderer Features の一覧は「Render Pipeline Asset の Inspector」（FR-INS-09。`RenderPipelineAssetDesc`）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

表示の値が Rendering Debugger と一致する（値の取得と一致は ViewModel テスト。UI 自動化は要素の存在だけを見る）。

表示: Renderer Feature の状態、Hash Occupancy、パッチ数、パスの時間、Reset Cache、Rendering Debugger を開くボタン。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Lighting/RealtimeGiViewModel.cs` | `SDEngine.Editor.Core.Lighting.RealtimeGiViewModel` | Lighting ウィンドウの「Realtime GI: Surface Cache」の節。Renderer Feature の状態（決めたこと 2）、Hash Occupancy（%）、パッチ数（使用数 / 容量）、Allocate / Trace / Resolve の時間（ms）を持つ。値は GI パネル（FR-DBG-11）と同じ購読（`DebugSubscribe` / `DebugValues`）で受ける（D-EDT-16）。節が見えているあいだだけ購読する（決めたこと 3）。`ResetCacheCommand` は、GI パネルの `resetCache` のボタンのウィジェットを `DebugSetWidget` で押す。`OpenRenderingDebuggerCommand` は決めたこと 4 |
| Editor.Core | `Lighting/LightingViewModel.cs`（FR-LGT-01 で作ったもの。足す） | `LightingViewModel.RealtimeGi` | Realtime GI の節の ViewModel を持つ |
| Editor | `Lighting/LightingPanel.xaml(.cs)`（FR-LGT-01 で作ったもの。足す。パネルの AutomationId は `Panel_Lighting`） | — | S-13 の Realtime GI の節（折りたたみの見出し）。AutomationId は、既存の `Lighting.Environment.Sky` と同じ形で `Lighting.RealtimeGi.RendererFeature`、`.HashOccupancy`、`.Patches`、`.PassTimes`、`.ResetCache`、`.OpenRenderingDebugger` |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.cpp`（FR-DBG-11 で作ったもの。変える） | `resetCache` のボタンの働き | 押されたら `SurfaceCacheGIFeature::ResetCache()` を呼ぶ（D-EDT-16。新しいメッセージは作らない） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.h/.cpp`（変える） | `ResetCache()` | 次のフレームの最初に、ハッシュ表とパッチのバッファと使用数のカウンタを空にする（クリアのコンピュートを 1 回積む。FR-GI-05 の決めたこと 7 の「消す操作」）。Resolve の時間累積の履歴も捨てる |
| テスト | `Tests/Editor.Tests/Lighting/RealtimeGiViewModelTests.cs` | — | 値の取得と一致。同じ `DebugValues` を GI パネルの ViewModel（FR-DBG-01 の組み立て）と `RealtimeGiViewModel` に流し、同じ値になることを確かめる。Reset Cache で `DebugSetWidget` が送られることも確かめる |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheResetTests.cpp` | — | `resetCache` を押したあと、パッチ数が 0 になる（GPU のテスト） |
| テスト | `Tests/Editor.UiTests/Lighting/LightingWindowRealtimeGiTests.cs` | — | Realtime GI の節の要素の存在（FlaUI。L2） |

- デバッグ表示はここに置かない（D-GI-09）。値は GI パネルと同じもの（`SurfaceCacheStatistics`、パスごとの GPU 時間 FR-DBG-03）を、同じ通り道で受ける。通り道が同じなので、値の一致が保証される。
- 29_RenderingDebugger の S-14 の Reset Cache の注は、仕様書に足してある（D-PH-15、D-EDT-16）。

### 手順

1. `RealtimeGiViewModelTests`（下の 1、2）を先に書いて失敗を確かめる。
2. `RealtimeGiViewModel` を作り、`LightingViewModel` に足す。
3. `SurfaceCacheGIFeature::ResetCache()` と、`resetCache` のボタンの働きを作る。`SurfaceCacheResetTests`（下の 3）を通す。
4. `LightingPanel.xaml` に Realtime GI の節を足し、`LightingWindowRealtimeGiTests` を通す。
5. エディタを起動し、`test_cornell_box` を開いて Lighting ウィンドウの値が Rendering Debugger の GI パネルと同じ動きをすることを見る（目視の確かめは、最後の人の確認に回す）。

### テストコード

```csharp
// Tests/Editor.Tests/Lighting/RealtimeGiViewModelTests.cs
[Fact]
public void RealtimeGiShowsTheSameValuesAsTheGiPanel()
{
    var link = new FakeRuntimeLink();
    var giPanel = DebugPanelTestFactory.Create(SurfaceCacheDebugPanelDefinition.Json, link);
    var realtimeGi = new RealtimeGiViewModel(link, RenderPipelineAssetTestFactory.WithFeature("Surface Cache GI", enabled: true));
    realtimeGi.OnShown();  // 購読を始める
    link.RaiseDebugValues("GI", new { hashOccupancy = 0.38, patches = "99,614 / 262,144",
                                      allocateMs = 0.12, traceMs = 1.40, resolveMs = 0.35 });
    Assert.Equal(giPanel.ValueText("hashOccupancy"), realtimeGi.HashOccupancyText);
    Assert.Equal("38 %", realtimeGi.HashOccupancyText);
    Assert.Equal(giPanel.ValueText("patches"), realtimeGi.PatchesText);
    Assert.Equal("Allocate 0.12 ms   Trace 1.40 ms   Resolve 0.35 ms", realtimeGi.PassTimesText);
    Assert.Equal("Enabled", realtimeGi.RendererFeatureText);
}

[Fact]
public void ResetCachePressesTheGiPanelButton()
{
    var link = new FakeRuntimeLink();
    var realtimeGi = new RealtimeGiViewModel(link, RenderPipelineAssetTestFactory.WithFeature("Surface Cache GI", enabled: true));
    realtimeGi.ResetCacheCommand.Execute(null);
    Assert.Equal(("GI", "resetCache", "true"), link.SentDebugSetWidgets.Single());
}
```

```cpp
// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheResetTests.cpp
TEST_CASE("pressing reset cache empties the surface cache")
{
    GpuTestContext gpu;
    SurfaceCacheRun run(gpu, LoadTestScene("test_cornell_box"));
    run.RenderFrames(16);
    REQUIRE(run.ReadBackUsedPatchCount() > 0);
    run.SetPanelWidget<SurfaceCacheDebugPanel>("resetCache", true);  // DebugSetWidget と同じ関数
    run.RenderFrames(1);  // クリアは次のフレームの最初に積まれ、そのフレームの Allocate で埋まり始める
    CHECK(run.ReadBackUsedPatchCountAfterClear() == 0);  // クリアの直後（Allocate の前）のカウンタ
}
```

- 値の文字列（% と ms の桁）は、GI パネルの表示（FR-DBG-01 の組み立て）と同じ書き方の関数を使い、表示の一致も ViewModel テストで見る。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 値が Rendering Debugger と一致 | `RealtimeGiViewModelTests`: 同じ `DebugValues` を GI パネルの ViewModel と `RealtimeGiViewModel` に流し、各値が一致する | `Build/test-results.txt` の該当行 |
| 要素の存在（UI 自動化） | `LightingWindowRealtimeGiTests`: Renderer Feature、Hash Occupancy、Patches、パスの時間、Reset Cache、Open Rendering Debugger の要素がある | `Build/test-results.txt` の UI 自動化の行 |
| Reset Cache が効く | ViewModel テストで `DebugSetWidget` が送られることを、`SurfaceCacheResetTests` でパッチ数が 0 になることを確かめる | `Build/test-results.txt` の該当行 |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release。Lighting ウィンドウが購読しているとき） | `Build/test-results.txt` |

### 先に要るもの

- Lighting ウィンドウの Environment（FR-LGT-01。ウィンドウ本体）
- GI デバッグパネル（FR-DBG-11。同じ値の元）、パスごとの GPU 時間（FR-DBG-03）
- SCGI のキャッシュ本体（FR-GI-03）、Render Pipeline Asset の Inspector（FR-INS-09。Renderer Features の一覧）

### 実装で確かめること

- 1 つのパネルを、Rendering Debugger と Lighting ウィンドウの 2 か所が購読したとき、片方が購読をやめてももう片方に値が届き続けるか（FR-DBG-01 の購読の数え方）。
- クリアのコンピュートが、RenderGraph の外（フレームの最初）に積まれても、バリアの自動決定（FR-RG-02）と食い違わないか。食い違うときは、クリアを RenderGraph のパス（`SurfaceCacheClear`）にする。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 値は GI パネルと同じ `DebugSubscribe` / `DebugValues` で受け、同じ値であることを通り道で保証する。Reset Cache は GI パネルにボタンのウィジェットを 1 つ足し、`DebugSetWidget` で送る（D-EDT-16 と同じ）。29_RenderingDebugger の S-14 にボタンの注を足してから作る。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

2. 自己解決（D-PH-31）: Renderer Feature の状態は、エディタが持っている Render Pipeline Asset のドキュメント（FR-INS-09。ランタイムが読むのと同じもの）の Renderer Features の一覧から作り、「Enabled」「Disabled」「Not Added」の 3 つで出す（GI パネルにウィジェットを足さない）。理由: S-14 を変えずに済み、ランタイムと同じ設定の元を読むので食い違わない。
3. 自己解決（D-PH-31）: Realtime GI の節は、節が開いていてウィンドウが見えているあいだだけ GI パネルを購読し、閉じたら購読をやめる。理由: 統計の読み戻しを要るときだけにでき（FR-DBG-01 の「購読しているときだけ値を送る」と同じ）、購読の条件は ViewModel の 1 か所で変えられる。
4. 自己解決（D-PH-31）: Open Rendering Debugger は、Rendering Debugger のパネルを開いて（無ければ下段のタブに作る。Q-DBG-06）GI のタブを選ぶ。理由: S-13 から GI のデバッグ表示へ 1 回で移れ（D-GI-09 の「デバッグ表示は Rendering Debugger」）、タブを選ぶ関数は FR-DBG-01 のパネルの切り替えをそのまま使える。

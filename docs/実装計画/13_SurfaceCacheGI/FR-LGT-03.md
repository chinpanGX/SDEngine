# FR-LGT-03 Active Override の表示

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2、§3.5、§4 の S-13）、D-GI-05、D-GI-10、D-VOL-03、D-EDT-16、D-PH-15（「どの Volume から来たか」の並べ方、Edit in Inspector で選ぶ Volume）、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[csharp-editor](../../rules/csharp-editor.md)、[coding-style](../../rules/coding-style.md) から作った。値の元は「Volume デバッグパネル」（FR-DBG-06。`VolumeDebugPanel`、`VolumeBlendTrace`）、ウィンドウは「Lighting ウィンドウの Environment」（FR-LGT-01。`LightingViewModel`、`LightingPanel`）と「Realtime GI の状態パネル」（FR-LGT-02）、選択は「Hierarchy・Scene View・Inspector の選択共有」（FR-EDT-10。`SelectionService`）、9 項目は「SCGI オーバーライドの項目」（FR-GI-05）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

表示の値が VolumeStack と一致する（値の取得と一致は ViewModel テスト。UI 自動化は要素の存在だけを見る）。

表示: ブレンド後の SCGI の値と、どの Volume から来たか。Inspector で編集するボタン。ベイクの機能は持たない。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Lighting/ActiveOverrideViewModel.cs` | `SDEngine.Editor.Core.Lighting.ActiveOverrideViewModel` | 「Active Override」の節。ブレンド後の Surface Cache Global Illumination の 9 項目の値（決めたこと 3）と、寄与した Volume の名前の並び（影響の係数が 0 より大きく、SCGI のオーバーライドを持つ Volume を、適用する順に）。値は Volume デバッグパネル（FR-DBG-06）と同じ購読（`DebugSubscribe` / `DebugValues`）で、Camera のウィジェットにメインカメラ、Component のウィジェットに Surface Cache Global Illumination を選んで受ける（D-EDT-16）。`EditInInspectorCommand` で、最後に適用した Volume を選ぶ（`SelectionService`。FR-EDT-10。選び方は決めたこと 4） |
| Editor.Core | `Lighting/LightingViewModel.cs`（FR-LGT-01 で作ったもの。足す） | `LightingViewModel.ActiveOverride` | Active Override の節の ViewModel を持つ |
| Editor | `Lighting/LightingPanel.xaml(.cs)`（FR-LGT-01 で作ったもの。足す） | — | S-13 の Active Override の節。AutomationId は、既存の `Lighting.Environment.Sky` と同じ形で `Lighting.ActiveOverride.From`、`.Values`、`.EditInInspector` |
| RenderPipeline | `RenderPipeline/Debug/VolumeDebugPanel.cpp`（FR-DBG-06 で作ったもの。足す） | Volume の表の `entity` の列 | 適用した Volume ごとに、エンティティの GUID（`VolumeInput::entity`）を最後の列に足す（決めたこと 4） |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp`（ある。変えない見込み） | — | Volume のエンティティの GUID は、`VolumeInput::entity`（`RenderPipeline/Volume/VolumeInput.h`）として、すでに `RenderScene` に載っている。Volume パネルの名前も、この GUID から引いている |
| テスト | `Tests/Editor.Tests/Lighting/ActiveOverrideViewModelTests.cs` | — | 値の取得と一致。VolumeStack の値（Volume デバッグパネル FR-DBG-06 と同じ受信の値）を流し、表示の値と Volume の並びが一致する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/VolumeDebugPanelTests.cpp`（FR-DBG-06 で作ったもの。足す） | — | Volume の表の `entity` の列が、シーンの Volume のエンティティの ID と一致する |
| テスト | `Tests/Editor.UiTests/Lighting/LightingWindowActiveOverrideTests.cs` | — | Active Override の節の要素の存在（FlaUI。L2） |

- ベイクのボタンや欄は置かない（D-GI-10）。
- Volume デバッグパネルの値は、パネルを購読しているときだけ記録される（`VolumeBlendTrace`。FR-DBG-06）。Active Override の節が見えているあいだだけ購読する（FR-LGT-02 の決めたこと 3 と同じ）。

### 手順

1. `ActiveOverrideViewModelTests`（下の 1〜3）を先に書いて失敗を確かめる。
2. Volume デバッグパネルの表に `entity` の列を足し、`VolumeDebugPanelTests` に 1 件足して通す。Rendering Debugger の Volume パネルの ViewModel テスト（FR-DBG-06）が、列が増えても通ることを確かめる。
3. `ActiveOverrideViewModel` を作り、`LightingViewModel` に足す。
4. `LightingPanel.xaml` に Active Override の節を足し、`LightingWindowActiveOverrideTests` を通す。

### テストコード

```csharp
// Tests/Editor.Tests/Lighting/ActiveOverrideViewModelTests.cs
[Fact]
public void ActiveOverrideShowsBlendedValuesAndContributingVolumesInOrder()
{
    var link = new FakeRuntimeLink();
    var viewModel = new ActiveOverrideViewModel(link, new SelectionService());
    viewModel.OnShown();
    Assert.Equal(("Volume", "component", "SurfaceCacheGlobalIllumination"), link.SentDebugSetWidgets.Last());
    // Global（t = 1）と Hall_Box（t = 0.36）が SCGI を持ち、Fog_Box（t = 0.5）は SCGI を持たず、Far_Box は t = 0
    link.RaiseDebugValues("Volume", VolumeDebugValuesForTest.GlobalAndHallBox(intensity: (1.0, 2.0), result: 1.36));
    Assert.Equal(new[] { "Global Volume", "Hall_Box" }, viewModel.ContributingVolumes.Select(volume => volume.Name));
    Assert.Equal("1.360", viewModel.Value("intensity"));  // Volume パネルと同じ小数 3 桁
    Assert.Equal(9, viewModel.Values.Count);
}

[Fact]
public void VolumesWithoutTheOverrideOrWithZeroInfluenceAreNotListed()
{
    // Fog_Box（SCGI のオーバーライドを持たない）と Far_Box（t = 0）が並ばない
}

[Fact]
public void EditInInspectorSelectsTheLastAppliedVolume()
{
    var selection = new SelectionService();
    var link = new FakeRuntimeLink();
    var viewModel = new ActiveOverrideViewModel(link, selection);
    viewModel.OnShown();
    link.RaiseDebugValues("Volume", VolumeDebugValuesForTest.GlobalAndHallBox(intensity: (1.0, 2.0), result: 1.36));
    viewModel.EditInInspectorCommand.Execute(null);
    Assert.Equal(new[] { VolumeDebugValuesForTest.HallBoxEntityId }, selection.SelectedEntityIds);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 値が VolumeStack と一致 | `ActiveOverrideViewModelTests`: Global と Local を重ねたときの VolumeStack の値を流し、各値と Volume の並び（適用する順）が期待どおりになる。係数が 0 の Volume と、SCGI のオーバーライドを持たない Volume が並ばないことも確かめる | `Build/test-results.txt` の該当行 |
| 要素の存在（UI 自動化） | `LightingWindowActiveOverrideTests`: 来た Volume の名前、値の行、Edit in Inspector の要素がある | `Build/test-results.txt` の UI 自動化の行 |
| Edit in Inspector で Volume を選ぶ | ViewModel テストで、コマンドが選択を最後に適用した Volume に替えることを確かめる | `Build/test-results.txt` の該当行 |
| （補助）Volume の表の `entity` の列 | `VolumeDebugPanelTests` に足した 1 件 | `Build/test-results.txt` の該当行 |

### 先に要るもの

- Lighting ウィンドウの Environment（FR-LGT-01。ウィンドウ本体）、Realtime GI の状態パネル（FR-LGT-02。同じウィンドウの節と購読の決まり）
- SCGI オーバーライドの項目（FR-GI-05）
- Volume のコア（FR-VOL-01）、Volume デバッグパネル（FR-DBG-06。VolumeStack の値と影響する Volume の受け渡し）
- Hierarchy・Scene View・Inspector の選択共有（FR-EDT-10）

### 実装で確かめること

- Volume デバッグパネルの Camera と Component のウィジェットを Lighting ウィンドウが変えると、Rendering Debugger の Volume パネルの表示も変わるか（同じパネルの同じウィジェットのため）。変わるときは決めたこと 5 に従う。
- 「どの Volume から来たか」を、Volume のパラメータの override が SCGI のどれか 1 つでも ON のものと読むか、オーバーライドを Profile に持つだけで並べるか。仕様書は「SCGI のオーバーライドを持つ Volume」なので、持つだけで並べる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 「どの Volume から来たか」は、影響の係数が 0 より大きく、SCGI のオーバーライドを持つ Volume を、適用する順に名前で並べる。Edit in Inspector は、最後に適用した Volume を選ぶ。
2. 値は、Volume デバッグパネル（FR-DBG-06）と同じ購読（`DebugSubscribe` / `DebugValues`）で、メインカメラと Surface Cache Global Illumination を選んで受ける（D-EDT-16 と同じ）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: 値の行は、S-13 の図の一部ではなく、9 項目すべてを FR-GI-05 の並び（State、Intensity、Quality、Size、Distance Fallback、Sample Count、Warm-up Sample Multiplier、Temporal Smoothing、Patch Budget）で出し、数は Volume パネルと同じ小数 3 桁にする。SCGI のオーバーライドを持つ Volume が 1 つも無いときは、「from: Default」と Default Profile の値を出し、Edit in Inspector を無効にする。理由: 値の行をオーバーライドの型情報から作れ、項目が増えても ViewModel を変えずに済む。Default Profile の値が描画の Volume のブレンドに届いていないのは、D-PH-63 で 13 の前に直す（`default_profile_provider` を `scene_volume_manager.Update` に渡す）。
4. 自己解決（D-PH-31）: Edit in Inspector で選ぶ Volume は、Volume デバッグパネルの表に足したエンティティの GUID（`entity` の列。`VolumeInput::entity`）で引く（名前では引かない）。理由: 同じ名前の Volume があっても 1 つに決まり、Rendering Debugger の Volume パネルからの選択を足すときも同じ列を使える。
5. 自己解決（D-PH-31）: Lighting ウィンドウが Volume パネルの Camera と Component を変えると Rendering Debugger の表示も変わる場合は、Volume パネルを購読ごとに別の選択を持つ形（購読の ID ごとに Camera と Component を持つ）に変える。変わらない場合は今のままにする。理由: 2 つの画面が互いの選択を奪わず、直す場所が FR-DBG-01 の購読の 1 か所に決まる。

### 決めたこと（2026-12-01。D-GI-15）

6. Active Override の表示での選択（Edit in Inspector で選ぶ Volume）は、Rendering Debugger のパネルに反映しない（D-GI-15）。Rendering Debugger の Volume パネルに、選択を映す働きは作らない。要るとわかったら、そのときに足す。

# FR-SV-09 Stats の表示切り替え

| 項目 | 内容 |
|---|---|
| まとまり | [16 エディタの見た目の直し](../16_エディタの見た目の直し.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md)）、D-EDT-43、ビューポート内オーバーレイ表示（FR-SV-02）、Game View の Stats のトグル（`GameViewPanel.xaml` と `GameViewRecord.cpp` の形）から作った。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト: Stats の既定がオフで、切り替えると `SetViewOptions` の `showStats` が変わる。
2. ランタイムの単体テスト: `SetViewOptions` を受けたビューの設定の Stats の既定がオフで、`showStats` が true のときだけ、Scene View のフレームの Editor Overlay に Stats を渡す。
3. UI 自動化: ツールバーの Stats のトグルがあり、押すとオンになる。

### 今の形（2026-12-03 に調べた）

- `SetViewOptions` には、Game View 用の `showStats`（既定 false）がすでにある（`protocol.json`、`Runtime/EditorLink/Protocol/Messages.h:778`）。ランタイムは `ViewCameraService.cpp` の `ParseGameViewOptions` で、Game View の `view_id` のときだけ読む。プロトコルは変えない。
- Scene View は、`Runtime/Runtime/App/FrameRecord.cpp:179` で、`.stats = &context.debug.frame_stats` をいつも渡している。
- Game View の形: `GameViewRecord.cpp:154` の `show_stats ? &context.debug.frame_stats : nullptr`、`GameViewPanel.xaml:27` の `<ToggleButton Content="Stats" IsChecked="{Binding ShowStats}" />`。
- エディタの `SceneViewOptions.Send()`（`Editor/Editor.Core/SceneView/SceneViewOptions.cs`）は、`ShowStats` を載せていない。Scene View の設定は保存しない（Gizmos と同じ）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| EditorLink | `Runtime/EditorLink/ViewOptions.h`、`.cpp`（変える） | `ViewOptions::show_stats` | 既定 false。`Apply(const SetViewOptions&)` で `message.show_stats` を入れる（grid などと同じ場所）。8 行目のコメント「既定はすべてオン」を「Gizmos は既定オン、Stats は既定オフ」に直す |
| Runtime | `Runtime/Runtime/App/FrameRecord.cpp`（変える） | Scene View のオーバーレイ | `.stats = view_options.show_stats ? &context.debug.frame_stats : nullptr` |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（コメントだけ） | `SetViewOptions` | `show_stats` のコメントを「Game View と Scene View の Stats」に直す。`protocol.json` が正本なら、そちらの説明を直して `pwsh -NoProfile -File Tools/sd.ps1 protocol` で作り直す（手で書かない） |
| Editor.Core | `SceneView/SceneViewOptions.cs`（変える） | `ShowStats` | 既定 false。変えたら `Changed` と `Send()`。`Send()` の `SetViewOptions` に `ShowStats` を載せる |
| Editor.Core | `SceneView/SceneViewToolbarViewModel.cs`（変える） | `ShowStats` | `ShowGrid` と同じ形（`_options.ShowStats` を読み書きし、`Changed` で `OnPropertyChanged`） |
| Editor | `SceneView/SceneViewToolbar.xaml`（変える） | Stats のトグル | Gizmos のメニューの右に `<ToggleButton Content="Stats" IsChecked="{Binding ShowStats}" AutomationProperties.AutomationId="SceneViewStatsToggle" />` |
| Runtime.Tests | `Tests/Runtime.Tests/EditorLink/ViewOptionsTests.cpp`（足す） | — | 受け入れ条件 2 の前半（既定オフ、受けた値が入る） |
| Runtime.Tests | Scene View のフレームの組み立てのテスト（足す） | — | 受け入れ条件 2 の後半。`FrameRecord.cpp` の `EditorOverlayOptions` を作る所を関数に出してテストする（下の「実装で確かめること」） |
| Editor.Tests | `Tests/Editor.Tests/SceneView/SceneViewToolbarViewModelTests.cs`（足す） | — | 受け入れ条件 1 |
| Editor.UiTests | `Tests/Editor.UiTests/SceneView/SceneViewUiTests.cs`（足す） | — | 受け入れ条件 3。`TogglePattern` で押す（本物のマウスは使わない） |

- `Tests/Editor.UiTests/SceneView/StatsIntegrationTests.cs` は、Display Stats（Rendering Debugger）の値を読むテストで、オーバーレイの Stats の表示には依らない。変えない。
- `GizmosMenuScreenshotUiTests.cs` の Stats の除外は残す。
- Scene View の画像テスト（オーバーレイ込み）は、Stats を画像で見ていない（FR-SV-02）。既定オフで画像が変わったら、golden を書き換えずに報告する（D-TST-26）。

### 手順

1. テスト（受け入れ条件 1、2、3）を先に書き、失敗を確かめる。
2. `ViewOptions` に `show_stats` を足し、`FrameRecord.cpp` を直す。
3. `SceneViewOptions.ShowStats` と `Send()`、ツールバーのトグルを足す。
4. 関係するテストを回す。

### テストコード

```cpp
// Tests/Runtime.Tests/EditorLink/ViewOptionsTests.cpp（受け入れ条件 2 の前半）
TEST_CASE("Stats of the Scene View is off by default and follows SetViewOptions")
{
    EditorLink::ViewOptions options;
    CHECK_FALSE(options.show_stats);
    EditorLink::SetViewOptions message;
    message.show_stats = true;
    options.Apply(message);
    CHECK(options.show_stats);
}

// 受け入れ条件 2 の後半
TEST_CASE("The Scene View passes Stats to the Editor Overlay only when show_stats is true")
{
    FrameStats stats;
    EditorLink::ViewOptions options;
    CHECK(MakeSceneOverlayOptions(options, stats, nullptr).stats == nullptr);
    options.show_stats = true;
    CHECK(MakeSceneOverlayOptions(options, stats, nullptr).stats == &stats);
}
```

```csharp
// 受け入れ条件 1
[Fact]
public void StatsIsOffByDefaultAndToggleSendsShowStats()
{
    var channel = new FakeRuntimeChannel(connected: true);   // 既存のテストの記録用のチャンネル
    var options = new SceneViewOptions(channel);
    Assert.False(options.ShowStats);
    options.ShowStats = true;
    Assert.True(channel.Sent.OfType<SetViewOptions>().Last().ShowStats);   // 記録の読み方は FakeRuntimeChannel に合わせる
}

// 受け入れ条件 3（Editor.UiTests。TogglePattern で押す）
[Fact]
public void StatsToggleExistsAndTurnsOn()
{
    var toggle = SceneViewElements.Toolbar(app).FindFirstDescendant(cf => cf.ByAutomationId("SceneViewStatsToggle")).AsToggleButton();
    Assert.Equal(ToggleState.Off, toggle.ToggleState);
    toggle.Toggle();
    Assert.Equal(ToggleState.On, toggle.ToggleState);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel の既定と送る値 | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~SceneView"` | テストの結果の行 |
| 2. ランタイムの既定と Editor Overlay | `sd.ps1 build -Project Runtime.Tests` のあと `Build\tests\Debug\Runtime.Tests.exe -tc="*Stats*"` | doctest の結果の行 |
| 3. ツールバーのトグル | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~SceneViewUiTests"` | テストの結果の行 |
| （規約）Stats の統合テストが変わらず通る | `--filter "FullyQualifiedName~StatsIntegration"`（Editor.UiTests） | テストの結果の行 |
| （規約）警告 0 | `sd.ps1 build -Project Runtime`、`-Project Editor` | 結果の 1 行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- Scene View の画像テストは、受け入れ条件に無いので回さない（まとまりの終わりの `Test-Images.ps1` で見る）。

### 実装で確かめること

- `FrameRecord.cpp` のオーバーレイの設定を作る所を、doctest から呼べる関数に出す。Runtime.Tests は Runtime.exe のソースを直接コンパイルする形がある（`Tests/Runtime.Tests/Runtime.Tests.vcxproj` の `CommandLine.cpp` と同じ）。新しいファイルに出すならその形で足し、`FrameRecord.cpp` ごと足すと依存が多すぎるときは、関数だけを小さいファイルに出す。

### 確認したいこと

- 無い（D-EDT-43 で決めた範囲で作る）。

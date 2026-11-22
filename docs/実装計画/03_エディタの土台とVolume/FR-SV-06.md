# FR-SV-06 Gizmos メニューの表示切替

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05 の WPF のツールバー）、Q-VP-05（ツールバーはビューの外の WPF）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（ギズモの表示はランタイムが持ち、エディタは制御のコマンド `SetViewOptions` で置く）、D-EDT-22（Gizmos メニューに Volume の項目を足す）、D-ENG-52 から作った。

グリッドとアイコンを実際に描くのは、ビューポート内の表示（FR-SV-02）の `GridRenderer` と `IconRenderer` で、表で前にある。この要件では、メニューの切り替えと、ランタイムへの伝達と、2 つの描画への受け渡しまでを作る。

Gizmos メニューには、Grid と Icons に加えて Volume の項目を置く（Unity の Gizmos メニューと同じく型ごとの切り替え。既定は有効。D-EDT-22）。Volume の項目の値は、この要件でランタイムの `ViewOptions` まで運び、Local Volume のギズモ（FR-SV-07。表ですぐ後ろ）がそれを見て描くかを決める。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `SceneView/SceneViewToolbarViewModel.cs`（変える） | `ShowGrid`、`ShowIcons`、`ShowVolume`、`ToggleGridCommand`、`ToggleIconsCommand`、`ToggleVolumeCommand` | Gizmos メニューの 3 つの切り替え。既定はすべてオン（Unity と同じ。Volume は D-EDT-22）。変わったら `SceneViewOptions`（FR-SV-03 の `SceneView/SceneViewOptions.cs`） の `Gizmos` を変える。送るのは `SceneViewOptions` で、今の値をすべて載せた `SetViewOptions{viewId, cameraSpeed, gizmos{grid, icons, volume}, …}` を送る（最新が勝つ。つなぎ直したら送り直す）。値はエディタを閉じると忘れる（起動のたびに既定値） |
| Editor.Core、EditorLink | `SceneView/SceneViewOptions.cs`、`Runtime/EditorLink/Protocol/Messages.h`（足す） | `Gizmos`、構造体 `ViewGizmos{grid, icons, volume}` | `SceneViewOptions` と `SetViewOptions` の本文に `gizmos` を足し（FR-EDT-03 で型情報に足した `struct`）、生成物を書き直す |
| Editor | `SceneView/SceneViewToolbar.xaml`（変える） | `Gizmos v` のドロップダウン | チェックの付く 3 項目（Grid、Icons、Volume。D-EDT-22）。AutomationId を付ける |
| EditorLink | `Runtime/EditorLink/ViewOptions.h/.cpp` | `SDEngine::EditorLink::ViewOptions` | `SetViewOptions` のグリッド、アイコン、Volume の値を持つ。`ViewHost` が持ち、毎フレーム FR-SV-02 の `GridRenderer` と `IconRenderer` に渡す（オフなら描かない。アイコンがオフのときは ID バッファ（FR-SV-04）にもアイコンを描かない）。Volume の値は FR-SV-07 の `VolumeGizmoRenderer` が見る（D-EDT-22） |

- 表示の切り替えはドキュメントの編集ではないので、Undo に積まない（Undo は編集操作。D-EDT-10）。
- ランタイムが止まっていても切り替えられる。値はエディタが持ち、つないだときに送る（21 3.4 節の書き込み者の表「エディタが最後に知った値を持つ」）。
- Preferences は作らない（D-SCOPE-11）ので、切り替えは保存しない。

### 手順

1. `SceneViewOptions` と `SetViewOptions` に `gizmos` を足す。`SceneViewToolbarViewModel` のテスト（下の 1〜4）を先に書き、作る。
2. ツールバーに Gizmos のドロップダウンを置く。
3. ランタイムの `ViewOptions` で `SetViewOptions` の値を受けて持ち、`GridRenderer` と `IconRenderer` に渡す（C++ の単体テストは下の 5）。
4. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```csharp
// Tests/Editor.Tests/SceneView/GizmosMenuTests.cs
public sealed class GizmosMenuTests
{
    [Fact]
    public void GridAndIconsAreOnByDefault()  // 1
    {
        var toolbar = new SceneViewToolbarViewModel(new SceneViewOptions(viewId: 0, new FakeRuntimeChannel(connected: true)));
        Assert.True(toolbar.ShowGrid);
        Assert.True(toolbar.ShowIcons);
        Assert.True(toolbar.ShowVolume);   // D-EDT-22
    }

    [Fact]
    public void ToggleVolumeSendsSetViewOptionsWithTheNewValue()  // 6（D-EDT-22）
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var toolbar = new SceneViewToolbarViewModel(new SceneViewOptions(viewId: 0, channel));
        toolbar.ToggleVolumeCommand.Execute(null);
        Assert.False(channel.LastSent<SetViewOptions>().Gizmos.Volume);
        Assert.True(channel.LastSent<SetViewOptions>().Gizmos.Grid);
    }

    [Fact]
    public void ToggleGridSendsSetViewOptionsWithTheNewValue()  // 2
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var toolbar = new SceneViewToolbarViewModel(new SceneViewOptions(viewId: 0, channel));
        toolbar.ToggleGridCommand.Execute(null);
        Assert.False(toolbar.ShowGrid);
        Assert.False(channel.LastSent<SetViewOptions>().Gizmos.Grid);
    }

    [Fact]
    public void ToggleIconsKeepsTheGridAndTheCameraSpeed()  // 3
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var toolbar = new SceneViewToolbarViewModel(new SceneViewOptions(viewId: 0, channel)) { CameraSpeed = 3 };
        toolbar.ToggleIconsCommand.Execute(null);
        var sent = channel.LastSent<SetViewOptions>();
        Assert.True(sent.Gizmos.Grid);
        Assert.Equal(3, sent.CameraSpeed);
    }

    [Fact]
    public void ValuesAreSentAgainAfterReconnecting()  // 4
    {
        var channel = new FakeRuntimeChannel(connected: false);
        var toolbar = new SceneViewToolbarViewModel(new SceneViewOptions(viewId: 0, channel));
        toolbar.ToggleGridCommand.Execute(null);                  // 止まっているあいだに切り替える
        Assert.Empty(channel.Sent<SetViewOptions>());
        channel.RaiseConnected();
        Assert.Equal(toolbar.ShowGrid, channel.LastSent<SetViewOptions>().Gizmos.Grid);
    }
}
```

```cpp
// 5. Tests/Runtime.Tests/EditorLink/ViewOptionsTests.cpp
TEST_CASE("SetViewOptions updates the grid, icon and volume flags of the view")
{
    SDEngine::EditorLink::ViewOptions options;
    CHECK(options.show_grid);                 // 既定はオン
    CHECK(options.show_icons);
    CHECK(options.show_volume);               // D-EDT-22
    options.Apply(TestMessages::SetViewOptions({.grid = false, .icons = true, .volume = false}));
    CHECK_FALSE(options.show_grid);
    CHECK(options.show_icons);
    CHECK_FALSE(options.show_volume);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `GizmosMenuTests`、`ViewOptionsTests` | `Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- グリッドとアイコンが画面で消えたり出たりすることは、スクリーンショットを証拠に残す（FR-SV-02 が前にあるので、この要件で撮る。L3 の代わりにはしない）。

### 実装で確かめること

- WPF のドロップダウンの中のチェック付きの項目に、FlaUI から AutomationId で届くか（後で UI 自動化を足すときのため）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. グリッドとアイコンの表示の既定値は、両方オン（Unity と同じ）。Volume の項目（D-EDT-22）も既定は有効。
2. エディタを閉じて開き直したときに、切り替えを覚えない（起動のたびに既定値。Preferences は作らない。D-SCOPE-11）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. `SetViewOptions` は FR-SV-03 の `SceneViewOptions` だけが送り、いつも今の値をすべて載せる。この要件は `gizmos` を足し、ツールバーは `SceneViewOptions` の値を変えるだけにする（FR-SV-03、FR-PLC-04 と同じ形）。

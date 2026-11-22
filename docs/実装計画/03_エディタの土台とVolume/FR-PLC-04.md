# FR-PLC-04 グリッドスナップ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [28_配置](../../仕様書/エディタ/28_配置.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[28_配置](../../仕様書/エディタ/28_配置.md) §2、3.2 節の Q-PLC-02、S-05 の配置に関わる部分）、[23_SceneView](../../仕様書/エディタ/23_SceneView.md) のツールバー（`Snap 0.25 v`）、D-EDT-12、D-ENG-08、決定記録、規約から作った。移動・回転・拡大ギズモ（FR-SV-05）の上に作る。ギズモはランタイム側の ImGuizmo が描き、ドラッグを `GizmoBegin` / `GizmoUpdate` / `GizmoEnd` でエディタに知らせる（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節）。

### 受け入れ条件（仕様書のまま）

1. スナップ後の値が刻みの倍数になる（刻みの既定値は Q-PLC-02: 移動 0.25 m、回転 15°、拡大 0.1）。

要件の本文: グリッドスナップ（Ctrl を押しながらドラッグ。ImGuizmo の機能を使う）。刻みはツールバーの Snap で変える（Q-PLC-02）。頂点・面へのスナップは作らない（D-SCOPE-13）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `SceneView/SnapSettingsViewModel.cs` | `SDEngine.Editor.Core.SceneView.SnapSettingsViewModel` | `MoveStep`（既定 0.25）、`RotateStep`（既定 15）、`ScaleStep`（既定 0.1）。次の起動には引き継がない（毎回 Q-PLC-02 の既定値から始める）。変わったら `SceneViewOptions`（FR-SV-03 の `SceneView/SceneViewOptions.cs`） の `Snap` を変える。送るのは `SceneViewOptions` で、今の値をすべて載せた `SetViewOptions`（C §3 の一覧。`snap{move, rotate, scale}` を含む）を送る。つなぎ直したら送り直す |
| Editor.Core、EditorLink | `SceneView/SceneViewOptions.cs`、`Runtime/EditorLink/Protocol/Messages.h`（足す） | `Snap`、構造体 `ViewSnap{move, rotate, scale}` | `SceneViewOptions` と `SetViewOptions` の本文に `snap` を足し、生成物を書き直す |
| Editor | `SceneView/SceneViewToolbar.xaml`（足す） | — | ツールバーの `Snap 0.25 v`（23 の S-05）。ボタンの文字は移動の刻み。横の ▼ で小さな画面を開き、移動、回転、拡大の 3 つの数値欄を出す |
| EditorLink | `Runtime/EditorLink/GizmoController.h/.cpp`（FR-SV-05 で作るもの。D-ENG-52 の (1)）に足す | `SnapSettings`（構造体）と、受け取りの処理 | `SetViewOptions` で受けた刻みを持つ。ギズモのドラッグ中に Ctrl が押されていれば、`ImGuizmo::Manipulate` の `snap` 引数に、今のツール（移動、回転、拡大）の刻みを渡す。押されていなければ渡さない |

- スナップは ImGuizmo の機能で行う（D-EDT-12）。自前のスナップの計算は書かない。
- 刻みの値はエディタ側の表示の状態で、シーンのデータではない（保存しない。digest の対象でもない。21 の 3.4 節）。
- ImGuizmo の `.cpp` は RenderPipeline でビルドする（D-ENG-52 の (3)）。ビルドの設定は、表で先にある移動・回転・拡大ギズモ（FR-SV-05）で足してある（[libraries](../../rules/libraries.md)）。
- 受け入れ条件の「刻みの倍数」は、ドラッグで動いた量（`GizmoEnd` の値 − `GizmoBegin` の値）が刻みの倍数であることで判定する（下の「決めたこと」の 1。Unity の Ctrl ドラッグも動いた量をそろえる）。値そのものを丸める処理を ImGuizmo の外に足さない（D-EDT-12）。

### 手順

1. `SnapSettingsViewModel` のテストを先に書き（下の 1）、実装する。
2. ランタイムの `SnapSettings` の受け取りと、`Manipulate` への受け渡しを作る。
3. ImGuizmo をテストの中で動かす方法を確かめる（「実装で確かめること」の 1）。動かせたら、下の 2 のテストを書く。
4. ツールバーをつなぐ。
5. `Tests\RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/SceneView/SnapSettingsTests.cs
public class SnapSettingsTests
{
    [Fact]   // 1
    public void Default_steps_are_the_Q_PLC_02_values_and_changes_are_sent_to_the_runtime()
    {
        var channel = new FakeRuntimeChannel(connected: true);   // FR-EDT-05 の送信の偽物
        var snap = new SnapSettingsViewModel(new SceneViewOptions(viewId: 0, channel));

        Assert.Equal((0.25f, 15f, 0.1f), (snap.MoveStep, snap.RotateStep, snap.ScaleStep));
        snap.MoveStep = 0.5f;
        var sent = channel.LastSent<SetViewOptions>();
        Assert.Equal(0.5f, sent.Snap.Move);
        Assert.True(sent.Gizmos.Grid);                       // ほかの値も一緒に載る（全部送り）
    }
}
```

```cpp
// Tests/Runtime.Tests/EditorLink/GizmoSnapTests.cpp（2。受け入れ条件 1）
TEST_CASE("dragging the move gizmo with Ctrl moves the position by a multiple of the step")
{
    GizmoTestHarness harness;                 // ImGui の文脈を作り、合成したマウスとキーの入力でフレームを回す
    harness.SetSnap({.move = 0.25f, .rotate = 15.0f, .scale = 0.1f});
    harness.SetTransform({.local_position = {0.1f, 0.0f, 0.0f}});   // 始めの値は倍数でなくてよい
    harness.DragAxis(GizmoAxis::X, /*pixels=*/37, /*ctrl=*/true);   // 刻みの倍数にならない量だけ動かす

    const float moved = harness.GetTransform().local_position.x - 0.1f;   // GizmoEnd の値 − GizmoBegin の値
    CHECK(std::abs(moved / 0.25f - std::round(moved / 0.25f)) < 1e-5f);
    CHECK(moved != 0.0f);
}
// 回転（15°）、拡大（0.1）も同じ形で 1 つずつ置く。Ctrl を押さないときは倍数にならないことも確かめる
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 倍数の判定の許容 1e-5 は、配置と姿勢の CPU 計算の許容（[40_検証](../../仕様書/品質/40_検証.md) §3.7 の「配置と姿勢の CPU 計算」の行）に合わせた。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. スナップ後の値が刻みの倍数 | `GizmoSnapTests`（移動、回転、拡大）。動いた量（`GizmoEnd` − `GizmoBegin`）が刻みの倍数かで判定する | `Build/test-log.txt` の doctest の結果 |
| 刻みの既定値と送信 | `SnapSettingsTests` | `Build/test-results.txt` の「L1 C# unit tests」の行 |

- 実際の Scene View で Ctrl を押しながらギズモを動かす様子は、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

1. ImGuizmo を doctest の中で、ウィンドウ無しで動かせるか（ImGui の文脈に合成の入力を入れ、`Manipulate` を呼ぶ）。動かせなければ、FR-SV-05 の統合テストの形（ランタイムにドラッグの入力を送る）で確かめ、結果を報告する。
2. ImGuizmo のスナップが、ドラッグを始めた位置からの動いた量を刻みでそろえるのか、値そのものをそろえるのか（ImGuizmo のソースで確かめる）。どちらの作りでも、判定は動いた量で行う（「決めたこと」の 1）。値そのものをそろえる作りだったときは、そのことを記録する。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件の「刻みの倍数」は、動いた量（`GizmoEnd` の値 − `GizmoBegin` の値）が刻みの倍数であることで判定する（Unity の Ctrl ドラッグも動いた量をそろえる）。値そのものを丸める処理は足さない（D-EDT-12 の「ImGuizmo の機能を使う」を守る）。
2. ツールバーの Snap は、ボタンの横の ▼ で小さな画面を開き、移動、回転、拡大の 3 つの数値欄を出す。ボタンの文字は移動の刻み。
3. 刻みは次の起動に引き継がない（毎回 Q-PLC-02 の既定値から始める）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. スナップの刻みは、FR-SV-03 の `SceneViewOptions` に足し、`SetViewOptions` は今の値をすべて載せて送る（単独でスナップだけを送らない）。送信の偽物は FR-EDT-05 の `FakeRuntimeChannel`。

# FR-EDT-20 Scene View と Game View の再生中の色づけ

| 項目 | 内容 |
|---|---|
| まとまり | [16 エディタの見た目の直し](../16_エディタの見た目の直し.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md)）、D-EDT-47 (2)、D-EDT-48 (1)、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の既存の `SetPlayState`、「再生中の色づけとボタンの色」（FR-EDT-18）から作った。

### 先に要るもの

- 「再生中の色づけとボタンの色」（FR-EDT-18）。エディタ側の色づけ（WPF の層）がそろってから、ビューの中の色づけを足し、2 つの色が同じ 0.8 倍になることを並べて見る。

### 受け入れ条件（仕様書のまま）

1. ランタイムの単体テスト（doctest の L1）: 再生の状態（停止、再生、一時停止）から作る Scene View と Game View の Editor Overlay の設定で、色づけが再生と一時停止でオン、停止でオフになる。
2. UI 自動化（FlaUI の L2。本物の入力は使わない）: 動くもののないテストシーンを開き、停止中と再生中に Scene View を `CaptureFrame{editorOverlay: true}` で取ると、再生中の各画素が停止中の画素の 0.8 倍と、1 チャンネルあたり最大誤差 2/255 以内で合う。
3. 同じ手順で `editorOverlay: false` で取ると、再生中と停止中の画像が、画像テストの許容値（`Tests/tolerances.json`）の内で同じになる。

### 今の形（2026-12-05 に調べた）

- 再生の状態は `Runtime/Scene/PlayState.h` の `Scene::PlayState`（`Stopped`、`Playing`、`Paused`）。ランタイムは `context.scene.play_controller.GetState()` で読む（`Runtime/Runtime/App/FrameLoop.cpp`）。エディタは既存の `SetPlayState` で状態を変える。新しいメッセージは足さない（D-EDT-48 (1)）。
- Scene View の Editor Overlay は `Runtime/Runtime/App/FrameRecord.cpp` の `DrawEditorOverlay` で、`EditorLink::MakeSceneOverlayOptions`（`Runtime/EditorLink/ViewOptions.h`）で設定を作り、`RenderOverlay` のあと `RenderImGui` を呼ぶ。エディタにつないでいないときと、`CaptureFrame` の `editorOverlay` が false のときは描かない。
- Game View は `Runtime/Runtime/App/GameViewRecord.cpp` で、`EditorOverlayOptions` を 2 か所でその場で組み立て、SDR の出力のときだけ `RenderImGui` を呼ぶ。
- `EditorOverlayOptions`（`Runtime/RenderPipeline/EditorOverlay/EditorOverlay.h`）は、`draw_grid`、`draw_icons`、`draw_selection_outline`、`draw_volumes`、`stats`、`imgui_client`、`draw_no_camera` を持つ。`EditorOverlay::RenderImGui`（`EditorOverlay.cpp`）が、アイコン、Stats、カメラ無しの表示、ImGui のクライアントの順に描く。
- `CaptureFrame` は Scene View だけを取る（`Runtime/EditorLink/FrameCaptureService.cpp`）。受け入れ条件 2、3 は Scene View で確かめ、Game View は受け入れ条件 1 の設定で確かめる。
- 画像を 2 枚取って比べる形は `Tests/Editor.UiTests/Connection/RuntimeRestartImageTests.cs`（`CaptureFrame`、`PngDiff.Compare`、`PngDiff.LoadImageTestTolerance`、`PngDiff.IsWithin`）にある。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `EditorOverlay/EditorOverlay.h`（変える） | `EditorOverlayOptions::draw_play_tint`（bool、既定 false） | 再生中の色づけを描くか |
| RenderPipeline | `EditorOverlay/EditorOverlay.cpp`（変える） | `EditorOverlay::RenderImGui` | `draw_play_tint` のとき、ImGui のほかの表示を描いたあと、一番最後にビュー全体を黒、不透明度 20 %（アルファ 51/255）の四角で塗る（前面の描画リスト）。各画素が 0.8 倍になる。グリッド、アイコン、選択の輪郭、Stats も含めて色が付く |
| EditorLink | `ViewOptions.h`、`ViewOptions.cpp`（変える） | `MakeSceneOverlayOptions` に `Scene::PlayState` の引数を足す。`MakeGameOverlayOptions`（新規） | 両方とも、`PlayState` が `Stopped` 以外のとき `draw_play_tint` を true にする。`MakeGameOverlayOptions` は Game View の 2 か所の組み立てをまとめる（Stats、ImGui のクライアント、カメラ無し、再生の状態を受ける） |
| Runtime | `App/FrameRecord.cpp`（変える） | `DrawEditorOverlay` | `MakeSceneOverlayOptions` に `context.scene.play_controller.GetState()` を渡す |
| Runtime | `App/GameViewRecord.cpp`（変える） | Game View の描画 | 2 か所の組み立てを `MakeGameOverlayOptions` に置き換え、再生の状態を渡す |
| Runtime.Tests | `Tests/Runtime.Tests/EditorLink/PlayTintOptionsTests.cpp`（新規） | — | 受け入れ条件 1 |
| Editor.UiTests | `Tests/Editor.UiTests/Playback/PlayTintCaptureUiTests.cs`（新規） | — | 受け入れ条件 2、3 |

- 色はランタイムの定数（黒、アルファ 51/255）で持つ。エディタのテーマの「Playmode tint」（FR-EDT-18）と同じ値で、設定では変えない（D-EDT-47 (2)）。
- `MakeSceneOverlayOptions` の呼び出しは `FrameRecord.cpp` のほかに無いか、実装の最初に `rg MakeSceneOverlayOptions` で確かめ、すべて直す（`Runtime/Runtime/TestScenes.cpp` は `EditorOverlayOptions` をその場で作るので、既定の false のまま）。

### 手順

1. テスト 1、2、3 を先に書き、空のスタブでビルドを通して失敗を確かめる。
2. `EditorOverlayOptions::draw_play_tint` と `MakeSceneOverlayOptions`、`MakeGameOverlayOptions` を作り、テスト 1 を通す。
3. `EditorOverlay::RenderImGui` で四角を描き、`FrameRecord.cpp` と `GameViewRecord.cpp` から再生の状態を渡し、テスト 2、3 を通す。
4. 既存の `-tc="*ViewOptions*"`、`-ts` の Editor Overlay のテスト（`EditorOverlayTests.cpp`）と、`--filter "FullyQualifiedName~PlayStop"` の UI 自動化を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/EditorLink/PlayTintOptionsTests.cpp（受け入れ条件 1）
TEST_CASE("PlayTint is drawn on the Scene View and Game View only while playing or paused")
{
    const EditorLink::ViewOptions view_options{};
    const FrameStats stats{};
    for (const auto [state, expected] : {std::pair{Scene::PlayState::Stopped, false},
                                         std::pair{Scene::PlayState::Playing, true},
                                         std::pair{Scene::PlayState::Paused, true}})
    {
        CHECK(EditorLink::MakeSceneOverlayOptions(view_options, stats, nullptr, state).draw_play_tint == expected);
        CHECK(EditorLink::MakeGameOverlayOptions(nullptr, nullptr, true, state).draw_play_tint == expected);
    }
}
```

```csharp
// Tests/Editor.UiTests/Playback/PlayTintCaptureUiTests.cs（受け入れ条件 2、3。本物の入力は使わない）
[Fact]
public async Task PlayTintMultipliesSceneViewBy08()
{
    using var editor = EditorApp.LaunchConnected(scene: StaticScene);    // 既存の起動の手助け。動くもののないシーン
    var stoppedOverlay = await CaptureAsync(editor, editorOverlay: true);
    var stoppedPlain = await CaptureAsync(editor, editorOverlay: false);
    editor.FindById("Playback.Play").Patterns.Invoke.Pattern.Invoke();
    await WaitForPlayStateAsync(editor, "playing");
    editor.FindById("Playback.Pause").Patterns.Invoke.Pattern.Invoke();  // 一時停止で絵を止める（色づけは続く）
    await WaitForPlayStateAsync(editor, "paused");
    var playingOverlay = await CaptureAsync(editor, editorOverlay: true);
    var playingPlain = await CaptureAsync(editor, editorOverlay: false);

    var maxError = PngDiff.MaxErrorAgainstScaled(stoppedOverlay, playingOverlay, scale: 0.8);  // 期待 = 停止中 × 0.8
    Assert.True(maxError <= 2, $"再生中の色づけが 0.8 倍から外れた: 最大誤差 {maxError}/255");

    var plain = PngDiff.Compare(stoppedPlain, playingPlain);
    Assert.True(PngDiff.IsWithin(plain, PngDiff.LoadImageTestTolerance()), "editorOverlay が false でも色が付いた");
}
```

- `PngDiff` に、片方を定数倍して比べる手助け（`MaxErrorAgainstScaled`）が無ければ、テストの側に足す。許容値は受け入れ条件の 2/255 で、`Tests/tolerances.json` は変えない。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 状態ごとの設定 | `pwsh -NoProfile -File Tools/sd.ps1 build -Project Runtime.Tests` のあと `Build\tests\Debug\Runtime.Tests.exe -tc="*PlayTint*"` | テストの結果の行 |
| 2. 再生中は 0.8 倍 | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~PlayTintCapture"` | テストの結果の行 |
| 3. editorOverlay が false では色が付かない | 同上 | 同上 |
| （規約）既存の Editor Overlay と ViewOptions のテスト | `Runtime.Tests.exe -tc="*ViewOptions*"`、`EditorOverlayTests.cpp` のテストケース | テストの結果の行 |
| （規約）C++ の警告 0 | `pwsh -NoProfile -File Tools/sd.ps1 build -Project Runtime` | 結果の 1 行 |

- 停止中と再生中の Scene View と Game View のスクリーンショットを証拠に残す。利用者がまとまりのマージ後に、FR-EDT-18 の WPF の層と色が合っているかを見る。

### 実装で確かめること

- Game View が HDR の出力のとき、今は `RenderImGui` を呼ばない（`GameViewRecord.cpp` の `sdr_target`）。このとき色づけも出ない。実装の最初に、エディタの Game View が HDR の出力になる場面があるかを確かめ、あれば実装せずに報告する（仕様書は Game View の出力すべてに重ねるとしているため）。
- 黒の不透明度 20 % をブレンドする色の空間（バックバッファが sRGB の形式か）で、各画素が 0.8 倍になるか。sRGB の形式で線形の空間でブレンドされると、保存した値は 0.8 倍にならない。テスト 2 で外れたら、ブレンドの空間を合わせる。
- テストシーン: 動くもの（アニメーション、時間で変わる効果、TAA のような前のフレームを使う効果）が無い既存のシーンを選ぶ。一時停止で絵が止まるかを、テスト 3 で確かめる。

### 確認したいこと

- 無い（D-EDT-48 で決めた）。

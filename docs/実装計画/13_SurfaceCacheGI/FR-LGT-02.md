# FR-LGT-02 Realtime GI の状態パネル

| 項目 | 内容 |
|---|---|
| まとまり | [13 Surface Cache GI](../13_SurfaceCacheGI.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2、§4 の S-13）、D-GI-09、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[csharp-editor](../../rules/csharp-editor.md)、規約から作った。

### 受け入れ条件（仕様書のまま）

表示の値が Rendering Debugger と一致する（値の取得と一致は ViewModel テスト。UI 自動化は要素の存在だけを見る）。

表示: Renderer Feature の状態、Hash Occupancy、パッチ数、パスの時間、Reset Cache、Rendering Debugger を開くボタン。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Editor.Core/Lighting/RealtimeGiViewModel.cs` | `SDEngine.Editor.Core.Lighting.RealtimeGiViewModel` | Lighting ウィンドウの「Realtime GI: Surface Cache」の節。Renderer Feature の状態、Hash Occupancy、パッチ数（使用数 / 容量）、Allocate / Trace / Resolve の時間を持つ。Reset Cache と Open Rendering Debugger のコマンド |
| Editor | `Editor/Lighting/LightingWindow.xaml`（「Lighting ウィンドウの Environment」FR-LGT-01 で作ったもの。足す） | — | S-13 の Realtime GI の節。部品に AutomationId を付ける |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.h/.cpp`（変える） | `ResetCache()` | キャッシュを空にする。Reset Cache のコマンドで呼ぶ |
| テスト | `Tests/Editor.Tests/Lighting/RealtimeGiViewModelTests.cs` | — | 値の取得と一致。Rendering Debugger の GI パネル（FR-DBG-11）の ViewModel と同じ値を受けて、同じ値になることを確かめる |
| テスト | `Tests/Editor.UiTests/LightingWindowUiTests.cs`（足す） | — | Realtime GI の節の要素の存在 |

- デバッグ表示はここに置かない（D-GI-09）。値は GI パネルと同じもの（`SurfaceCacheStatistics`、パスごとの GPU 時間 FR-DBG-03）を使う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 値が Rendering Debugger と一致 | `RealtimeGiViewModelTests`: 同じ受信の値を GI パネルの ViewModel と `RealtimeGiViewModel` に流し、各値が一致する | xUnit の結果（`Build/test-log.txt`） |
| 要素の存在（UI 自動化） | `LightingWindowUiTests`: Renderer Feature、Hash Occupancy、Patches、パスの時間、Reset Cache、Open Rendering Debugger の要素がある | `Build/test-results.txt` の UI 自動化の行 |
| Reset Cache が効く | ViewModel テストで、コマンドが送られることを確かめる。ランタイム側は、`ResetCache()` のあとにパッチ数が 0 になる CPU / GPU のテスト | xUnit と doctest の結果 |

### 先に要るもの

- Lighting ウィンドウの Environment（FR-LGT-01。ウィンドウ本体）
- GI デバッグパネル（FR-DBG-11。同じ値の元）、パスごとの GPU 時間（FR-DBG-03）
- SCGI のキャッシュ本体（FR-GI-03）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **値と Reset Cache の通り道。** [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) に、Lighting ウィンドウの値とキャッシュのリセットのメッセージが無い。（おすすめ: 値は GI パネルと同じ `DebugSubscribe` / `DebugValues` で受け、同じ値であることを通り道で保証する。Reset Cache は GI パネルにボタンのウィジェットを 1 つ足し、`DebugSetWidget` で送る。S-14 にボタンが無いので、29_RenderingDebugger の S-14 の注に一行足してから作る）

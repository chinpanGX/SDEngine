# FR-LGT-03 Active Override の表示

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2、§4 の S-13）、D-GI-05、D-GI-10、D-VOL-03、D-EDT-16、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[csharp-editor](../../rules/csharp-editor.md)、規約から作った。

### 受け入れ条件（仕様書のまま）

表示の値が VolumeStack と一致する（値の取得と一致は ViewModel テスト。UI 自動化は要素の存在だけを見る）。

表示: ブレンド後の SCGI の値と、どの Volume から来たか。Inspector で編集するボタン。ベイクの機能は持たない。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Editor.Core/Lighting/ActiveOverrideViewModel.cs` | `SDEngine.Editor.Core.Lighting.ActiveOverrideViewModel` | 「Active Override」の節。ブレンド後の Surface Cache Global Illumination の値（State、Intensity、Quality、Size、Sample Count、Temporal Smoothing など）と、寄与した Volume の名前の並び（影響の係数が 0 より大きく、SCGI のオーバーライドを持つ Volume を、適用する順に）。値は Volume デバッグパネル（FR-DBG-06）と同じ購読（`DebugSubscribe` / `DebugValues`）で、メインカメラと Surface Cache Global Illumination を選んで受ける（D-EDT-16）。Edit in Inspector のコマンドで、最後に適用した Volume を選ぶ（選択の共有 FR-EDT-10） |
| Editor | `Editor/Lighting/LightingWindow.xaml`（足す） | — | S-13 の Active Override の節。部品に AutomationId を付ける |
| テスト | `Tests/Editor.Tests/Lighting/ActiveOverrideViewModelTests.cs` | — | 値の取得と一致。VolumeStack の値（Volume デバッグパネル FR-DBG-06 と同じ受信の値）を流し、表示の値と Volume の並びが一致する |
| テスト | `Tests/Editor.UiTests/LightingWindowUiTests.cs`（足す） | — | Active Override の節の要素の存在 |

- ベイクのボタンや欄は置かない（D-GI-10）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 値が VolumeStack と一致 | `ActiveOverrideViewModelTests`: Global と Local を重ねたときの VolumeStack の値を流し、各値と Volume の並び（適用する順）が期待どおりになる。係数が 0 の Volume と、SCGI のオーバーライドを持たない Volume が並ばないことも確かめる | xUnit の結果（`Build/test-log.txt`） |
| 要素の存在（UI 自動化） | `LightingWindowUiTests`: 来た Volume の名前、値の行、Edit in Inspector の要素がある | `Build/test-results.txt` の UI 自動化の行 |
| Edit in Inspector で Volume を選ぶ | ViewModel テストで、コマンドが選択を最後に適用した Volume に替えることを確かめる | xUnit の結果 |

### 先に要るもの

- Lighting ウィンドウの Environment（FR-LGT-01。ウィンドウ本体）
- SCGI オーバーライドの項目（FR-GI-05）
- Volume のコア（FR-VOL-01）、Volume デバッグパネル（FR-DBG-06。VolumeStack の値と影響する Volume の受け渡し）
- Hierarchy・Scene View・Inspector の選択共有（FR-EDT-10）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 「どの Volume から来たか」は、影響の係数が 0 より大きく、SCGI のオーバーライドを持つ Volume を、適用する順に名前で並べる。Edit in Inspector は、最後に適用した Volume を選ぶ。
2. 値は、Volume デバッグパネル（FR-DBG-06）と同じ購読（`DebugSubscribe` / `DebugValues`）で、メインカメラと Surface Cache Global Illumination を選んで受ける（D-EDT-16 と同じ）。

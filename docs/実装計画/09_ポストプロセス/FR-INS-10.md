# FR-INS-10 Color Curves 用カーブエディタ

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、D-PP-05（カーブエディタは自作）、D-EDT-09、D-EDT-10）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Curve の保存形式、Profile をファイルに書く時期）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. カーブの編集と保存の往復。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Editor.Core/Volume/AnimationCurveData.cs` | `AnimationCurveData`、`CurveKey` | Curve パラメータの値。キーの配列（`time`、`value`、`inTangent`、`outTangent`）と `preWrap`、`postWrap`（[13_Volume](../../仕様書/描画/13_Volume.md) §3.2。weighted は持たない）。Hue vs Hue、Hue vs Sat は、URP と同じく色相の軸で端がつながるカーブとして `preWrap` と `postWrap` を Loop にする |
| Editor.Core | `Editor.Core/Inspector/CurveEditorViewModel.cs` | `CurveEditorViewModel` | キーの追加（ダブルクリック）、移動（ドラッグ）、削除（Delete キー）、接線の向きのドラッグだけを作る（接線のモードの切り替えとプリセットは作らない）。編集は Undo のコマンドで行い、ドラッグは 1 回の Undo にまとめる（D-EDT-10）。変更はメモリ上の Profile に入れ、未保存マークを付ける（保存は Ctrl+S。13_Volume §3.2） |
| Editor.Core | `Editor.Core/Inspector/ColorCurvesEditorViewModel.cs` | `ColorCurvesEditorViewModel` | Color Curves の 8 本（Master / Red / Green / Blue / Hue vs Hue / Hue vs Sat / Sat vs Sat / Lum vs Sat）から編集するカーブを選ぶ |
| Editor | `Editor/Inspector/CurveEditor/CurveEditorControl.xaml(.cs)` | `CurveEditorControl` | カーブを描き、キーと接線をマウスで動かす WPF の部品 |
| Editor | `Editor/Inspector/CurveEditor/CurveParameterDrawer.cs` | `CurveParameterDrawer` | Curve 型のパラメータを Volume の Inspector に出す PropertyDrawer。属性で自己登録する（D-EDT-09）。Color Curves の Inspector の中にカーブの選択と編集の領域を出す |
| Tests | `Tests/Editor.Tests/Inspector/CurveEditorViewModelTests.cs` | — | 受け入れ条件 1。Undo で編集前に戻ること。Hue vs Hue の端がつながること |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. カーブの編集と保存の往復 | `CurveEditorViewModelTests`: キーを足し、動かし、消し、接線を変えたあと、Profile を保存して読み込み直し、カーブが完全一致する（D-TST-04 のシリアライズの往復） | `Build/test-log.txt` の xUnit の結果 |
| （関連）描画への反映 | 編集したカーブで、カラーグレーディング効果（FR-PP-04）の LUT が変わることを、ランタイムを起動して手で確かめ、スクリーンショットを残す（合否には入れない） | スクリーンショット |

### 先に要るもの

- カラーグレーディング効果（FR-PP-04。Color Curves）
- Volume の Inspector（FR-INS-06）、Volume Profile の保存と読み込み（FR-VOL-02）
- 全編集操作の Undo / Redo（FR-EDT-08）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 作る操作は、キーの追加（ダブルクリック）、移動（ドラッグ）、削除（Delete キー）、接線の向きのドラッグだけ。接線のモードの切り替え（Unity の Auto / Linear / Constant など）と、カーブのプリセットは作らない。
- Hue vs Hue などの繰り返すカーブは、URP と同じく色相の軸で端がつながるカーブとして扱い、`preWrap` と `postWrap` を Loop にする。

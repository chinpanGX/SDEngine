# FR-TOON-07 MToon マテリアルの Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 の S-11 の図と表）、Q-TOON-03（UV アニメーションは後回し）、D-EDT-13、D-TST-06、D-PH-10（FlaUI）、D-ENG-52（`Runtime/EditorLink/`）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

(1) ViewModel テスト（C#、L1）: 下の S-11 の表の全項目が ViewModel に並び、既定値が表の値になる。値を変えると、ランタイムへの変更のメッセージが 1 件出て、Undo で元の値に戻る。(2) UI 自動化（FlaUI、L2。D-PH-10。範囲は [40_検証](../../仕様書/品質/40_検証.md)）で、S-11 の表の全項目が画面に並ぶ。画素の見た目は判定しない（01 の「S-11 と同じ見た目（L3）」は、この 2 つに替えた）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Editor.Core/Inspector/MToonMaterialInspectorViewModel.cs` | `MToonMaterialInspectorViewModel` | S-11 の表の全項目（UV Animation の行を除く）を、Rendering / Lighting / Global Illumination / Emission / Rim / Outline の折りたたみに並べる。既定値は表の値。値の変更はコマンドにして Undo に積み、ランタイムへ送る |
| Editor.Core | `Editor.Core/Assets/VrmMaterialOverrides.cs` | `VrmMaterialOverrides` | 編集した MToon の値を、VRM の `.meta` にマテリアルごとの上書きの値として持つ。保存の操作のときに書く（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4 の「Profile をファイルに書く時期」と同じ扱い）。`.vrm` は書き換えない |
| Asset | `Asset/Vrm/VrmImporter.cpp`（足す） | — | 読み込むとき、`.meta` のマテリアルごとの上書きの値を `MToonMaterialDesc` に当てる |
| Editor | `Editor/Inspector/MToonMaterialInspectorView.xaml` | — | S-11 の並びの画面。UV Animation の折りたたみは「(later)」で、中身を出さない（Q-TOON-03） |
| EditorLink | `Runtime/EditorLink/` のメッセージの適用（足す） | — | MToon の値の変更を受け、`MToonMaterialGpu`（FR-TOON-02）を更新する（D-ENG-52） |
| テスト | `Tests/Editor.Tests/Inspector/MToonMaterialInspectorViewModelTests.cs` | — | 受け入れ条件 (1)。上書きの値を `.meta` に書いて読み直すと一致することも確かめる |
| テスト | `Tests/Editor.UiTests/Inspector/MToonMaterialInspectorUiTests.cs` | — | 受け入れ条件 (2) |

- 項目名と既定値は `VRMC_materials_mtoon` 1.0 の仕様にそろえる（§4 の表）。
- 「S-11 の表の全項目」は、UV Animation の行（後回し。Q-TOON-03）を除いて数える。UV Animation は折りたたみの見出しだけがあることを確かめる。
- `.vrm` は配布されたままのバイト列を変えない（[43_資材](../../仕様書/キャラクター/43_資材.md) §3.1 の `.gitattributes` の注）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) 全項目が ViewModel に並び、既定値が表の値。変更でメッセージ 1 件、Undo で戻る | xUnit の ViewModel テスト（L1）。S-11 の表（UV Animation の行を除く）を期待値の一覧としてテストに持つ | `Build/test-results.txt` の該当行 |
| (2) S-11 の表の全項目が画面に並ぶ | `Tests/Editor.UiTests/` の FlaUI のテスト（L2）で、VRM のマテリアルを選び、項目の名前を照らし合わせる。UV Animation は折りたたみの見出しだけを確かめる。画素は比べない | `Build/test-results.txt` の該当行 |

### 先に要るもの

- VRM 1.0 の読み込み（FR-TOON-01）、MToon のシェーディング（FR-TOON-02）
- コンポーネントの折りたたみヘッダと行（FR-INS-02）、アセット参照フィールドの割り当て（FR-INS-07。テクスチャの欄）
- GUID と .meta（FR-PRJ-05）
- 全編集操作の Undo / Redo（FR-EDT-08）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 編集した MToon の値は、`.vrm` を書き換えず、VRM の `.meta` にマテリアルごとの上書きの値として保存する（保存の操作のときに書く。25_Inspector §3.4 と同じ扱い）。
2. UV Animation の行は、ViewModel と画面の照らし合わせから外し、折りたたみの見出しだけがあることを確かめる。

# FR-INS-08 Material（Lit）の Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBR ライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、§4 の S-09）、D-RND-03（Lit マテリアルの入力）、D-CNV-05（Smoothness）、§3.4 の「Profile をファイルに書く時期」（Material も同じ）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

UI 自動化（FlaUI）: S-09 の要素が、02 の S-09 の並びと名前で存在する（画素は判定しない）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Editor.Core/Inspector/LitMaterialInspectorViewModel.cs` | `LitMaterialInspectorViewModel` | S-09 の項目（Shader、Surface Options の Surface Type / Alpha Clipping / Double Sided、Surface Inputs の Base Map / Metallic Map / Smoothness / Normal Map / Occlusion Map / Emission）を並べる。値の変更はコマンドにして Undo に積み、ランタイムへ送る |
| Editor.Core | `Editor.Core/Assets/MaterialDocument.cs`（足す） | `MaterialDocument` | メモリ上の Material の編集と未保存マーク（*）。保存の操作のときにシーンと一緒に書く（§3.4） |
| Editor | `Editor/Inspector/LitMaterialInspectorView.xaml` | — | S-09 の並びの画面。Project でマテリアルを選んだときも、Mesh Renderer から開いたときも同じ表示 |
| Runtime.exe | エディタとの通信の受け口（足す） | — | Material の値の変更を受け、Lit マテリアルの GPU 側のデータ（FR-RND-01 の `LitMaterialGpu`）を更新する |
| テスト | `Tests/Editor.Tests/Inspector/LitMaterialInspectorViewModelTests.cs` | — | 値の変更でメッセージが 1 件出て、Undo で戻ることを確かめる（L1） |
| テスト | `Tests/Editor.UiTests/Inspector/LitMaterialInspectorUiTests.cs` | — | S-09 の要素の並びと名前を FlaUI で確かめる（L2） |

- 項目名は URP の Lit にそろえる（§4 の S-09 の注）。テクスチャの欄はアセット参照のフィールド（FR-INS-07）を使う。
- Surface Type が Transparent のマテリアルは、透明パス（FR-RND-03）で Premultiplied Alpha で描く（D-RND-04）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| S-09 の要素が並びと名前で存在する | `Tests/Editor.UiTests/` の FlaUI のテストで、Project で Material を選び、S-09 の要素の名前と並びを順に照らし合わせる。画素は比べない | `Build/test-results.txt` の該当行 |
| （補助）値の変更と Undo | ViewModel テスト（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01。Lit マテリアルの GPU 側）
- コンポーネントの折りたたみヘッダと行（FR-INS-02）、型情報からの自動表示（FR-INS-03）
- アセットの新規作成（FR-PRJ-04。Material の作成）、GUID と .meta（FR-PRJ-05）、アセット参照フィールドの割り当て（FR-INS-07）
- 全編集操作の Undo / Redo（FR-EDT-08）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **受け入れ条件が草案の「02 の S-09」を指している。** 草案は実装の根拠にしない（[documents](../../rules/documents.md)）。仕様書 §4 に S-09 を写してあるので、そちらを正にしてよいか。おすすめ: 仕様書 §4 の S-09 を正にし、受け入れ条件の文を「この仕様書の S-09」に直す（FR-INS-09 の書き方と同じ）。
2. **Alpha Clipping を有効にしたときのしきい値の欄。** S-09 の図にはチェックボックスしか無い。おすすめ: URP と同じく、有効のときだけ Threshold の行を出す（`visibleIf`。§3.4）。図に無い要素なので、UI 自動化の対象からは外す。

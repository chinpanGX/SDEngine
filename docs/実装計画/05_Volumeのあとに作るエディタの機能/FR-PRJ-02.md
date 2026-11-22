# FR-PRJ-02 Project のドラッグ＆ドロップ

| 項目 | 内容 |
|---|---|
| まとまり | [05 Volume のあとに作るエディタの機能](../05_Volumeのあとに作るエディタの機能.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、S-04、S-06）、[23_SceneView](../../仕様書/エディタ/23_SceneView.md) 3.4 節（埋め込みの 4 点）、[28_配置](../../仕様書/エディタ/28_配置.md)、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. Undo できる。
2. 統合テスト: ドロップに相当するメッセージを送り、エンティティが作られ、Undo で消える。
3. UI 自動化（FlaUI）: Project から Hierarchy と Inspector のアセット欄への落とし方を、実際のマウス入力で確かめる。
4. Scene View への落とし方は、「ランタイム画像の Scene View 表示」（FR-SV-01）の埋め込みの 4 点に従う（[23_SceneView](../../仕様書/エディタ/23_SceneView.md)）。

### 作るファイルとクラス（名前と役割だけ）

落とし先は 3 つ: Scene View（モデルのドラッグ配置、FR-PLC-02）、Hierarchy（作る）、Inspector のアセットフィールド（アセット参照フィールドの割り当て、FR-INS-07）。モデルのノード構成はランタイムに問い合わせる（Q-EDT-17、`QueryNodeTree`）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Project/AssetDragData.cs` | `SDEngine.Editor.Core.Project.AssetDragData` | ドラッグで運ぶ中身（アセットの GUID、サブアセットの fileID、種類） |
| Editor.Core | `Hierarchy/HierarchyDropHandler.cs` | `HierarchyDropHandler` | Hierarchy に落としたモデルのノード構成を `QueryNodeTree` で受け取り、GUID を発番して、階層まるごとを 1 回の Undo で作る。ランタイムが止まっている間は無効にし、「ランタイムを起動してください」と出す（U-12） |
| Editor | Project の一覧の項目、Hierarchy のツリー | WPF のドラッグ元と落とし先 | AutomationId を付ける |
| Editor.Tests | `Hierarchy/HierarchyDropHandlerTests.cs` | xUnit | 作成と Undo（ノード構成は固定の値を返す偽物で与える） |
| 統合テスト | ドロップの統合テスト（L2-i） | xUnit | 実際の Runtime.exe に問い合わせて作り、Undo で消える |
| Editor.UiTests | `ProjectDragDropUiTests.cs` | xUnit ＋ FlaUI | Project から Hierarchy と Inspector のアセット欄への実際のマウスのドラッグ |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Undo できる | `HierarchyDropHandlerTests`: ドロップで作った階層が、Undo 1 回で消え、Redo で同じ GUID で戻る | `Build/test-log.txt` の xUnit の結果 |
| 2. ドロップに相当するメッセージでエンティティが作られ、Undo で消える | 統合テストで、ドロップに相当するメッセージを送り、ランタイムのワールドのエンティティ数が増え、Undo で元に戻る | 同上 |
| 3. Hierarchy と Inspector のアセット欄への実際のマウス入力 | UI 自動化で、Project の項目を Hierarchy へドラッグしてエンティティができること、Inspector のアセット欄へドラッグして割り当たること | `Build/test-log.txt` の UI 自動化の結果 |
| 4. Scene View への落とし方 | FR-SV-01 の埋め込みの 4 点のとおり、ドロップ相当のメッセージの統合テストで判定し、実際のドラッグは最後の人の確認（L3）で見る | 同上と、最後の人の確認の記録 |

### 先に要るもの

- GUID と .meta（FR-PRJ-05）、Project のフォルダツリーとアセット一覧（FR-PRJ-01）
- Hierarchy のツリー表示と複数選択（FR-HIE-01）、Hierarchy のドラッグ＆ドロップ（FR-HIE-02）、全編集操作の Undo / Redo（FR-EDT-08）
- ランタイム画像の Scene View 表示（FR-SV-01）、glTF・テクスチャのインポータ（FR-PRJ-06。ノード構成の問い合わせに答える）
- Inspector への落とし方はアセット参照フィールドの割り当て（FR-INS-07）、Scene View への落とし方はモデルのドラッグ配置（FR-PLC-02）。どちらもまとまりの表でこのあと（確認したいこと 1）

### 確認したいこと（決まるまで作業の計画に書かない）

1. 作る順番。Inspector への落とし方（FR-INS-07）と Scene View への落とし方（FR-PLC-02）は、まとまりの表で FR-PRJ-02 より後にある。おすすめ: FR-PRJ-02 ではドラッグ元と Hierarchy への落とし方を作り、受け入れ条件 3 の Inspector の部分は FR-INS-07 のあと、4 は FR-PLC-02 のあとに確かめて、そこで状態を「検証済み」にする。
2. Hierarchy に落とせるアセットの種類。おすすめ: モデル（glTF、FBX。VRM の読み込み（FR-TOON-01）のあとは VRM も）だけがエンティティを作り、ほかの種類は落とせない表示にする。
3. Hierarchy に落としたときの位置と親。おすすめ: エンティティの上に落としたらその子に、空いた所なら最上位に作る。位置は Unity と同じく原点（モデルのルートの値のまま）。

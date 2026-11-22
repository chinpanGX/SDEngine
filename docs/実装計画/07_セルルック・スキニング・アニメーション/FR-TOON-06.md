# FR-TOON-06 ポーズの編集と保存

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 のボーンのポーズ付け）、D-TOON-05（ポーズはボーンの Transform としてシーンに保存する）、D-SCOPE-13（ボーンは Hierarchy から選ぶ）、D-SCOPE-10（Prefab は持たない）、D-CNV-09（GUID の表記）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

保存 → 読み込みでポーズが一致する。Undo できる

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/Components/VrmNodeReference.h`（FR-TOON-05 で作ったもの） | `SDEngine::Scene::VrmNodeReference` | VRM のアセットの GUID と glTF のノードの番号を、シーンの JSON に書く・読む（型情報に登録する。FR-ECS-05） |
| Scene | `Scene/Vrm/VrmInstantiator.cpp`（足す） | — | シーンを読み込んだとき、VRM から作ったエンティティ（メッシュとボーン）は、シーンに書かれたふつうのエンティティとして Transform ごと読む。`VrmNodeReference` からメッシュと skin を VRM のアセットに結び直す |
| Scene | シーンの保存と読み込み（足す） | — | VRM から作ったエンティティを、ふつうのエンティティとして Transform ごと全部シーンの JSON に書く（D-TOON-05） |
| Editor.Core | Hierarchy の ViewModel（足す） | — | ボーンのエンティティを VRM の下のツリーに並べ、選べるようにする（§4 の図） |
| Editor.Core | ギズモのコマンド（足す） | — | ボーンを選んで回転ギズモ（E）でドラッグしたとき、1 回のドラッグを 1 回の Undo にする（FR-SV-05 と同じ仕組み） |
| テスト | `Tests/Runtime.Tests/Scene/PoseSerializationTests.cpp` | — | ポーズを付けて保存し、読み込んだあとのボーンの Transform と `VrmNodeReference` が一致することを確かめる |
| テスト | `Tests/Editor.Tests/Hierarchy/BonePoseUndoTests.cs` | — | ボーンの回転の変更が Undo で戻ることを確かめる |

- ボーンを Scene View に表示してクリックで選ぶ機能は作らない（D-SCOPE-13）。
- ポーズが変わったら、スキニング（FR-TOON-05）が変形し直す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 保存 → 読み込みでポーズが一致する | ボーンにポーズを付けたシーンを保存して読み込み、全ボーンの Transform を比べる（L1。シリアライズの往復は完全一致。D-TST-04）。エディタからの保存は、統合テストでランタイムに読ませて比べる（L2） | `Build/test-results.txt` の該当行 |
| Undo できる | ViewModel テストで、回転の変更 → Undo で元の Transform に戻り、ランタイムへ戻しのメッセージが出ることを確かめる（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- スキニング（glTF の skin 変形）（FR-TOON-05）
- 移動・回転・拡大ギズモ（FR-SV-05）、Hierarchy のツリー表示と複数選択（FR-HIE-01）
- 全編集操作の Undo / Redo（FR-EDT-08）、シーンの保存と読み込み（FR-EDT-09）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. VRM をシーンに置いたときの保存の形: VRM のアセットの GUID と glTF のノードの番号をボーンのエンティティに持たせ、ボーンのエンティティはふつうのエンティティとして Transform ごと全部書く（Unity の Prefab を展開した形に近く、読み込みが単純）。

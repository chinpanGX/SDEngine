# FR-TOON-06 ポーズの編集と保存

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 のボーンのポーズ付け）、D-TOON-05（ポーズはボーンの Transform としてシーンに保存する）、D-TOON-10（エンティティを作るのも保存するのもエディタ）、D-ENG-59（シーンは Unity と同じ YAML）、D-SCOPE-13（ボーンは Hierarchy から選ぶ）、D-SCOPE-10（Prefab は持たない）、D-CNV-09（GUID の表記）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

保存 → 読み込みでポーズが一致する。Undo できる

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/Components/VrmNodeReference.h`（FR-TOON-05 で作ったもの） | `SDEngine::Scene::VrmNodeReference` | VRM のアセットの GUID と glTF のノードの番号を持つ。型情報に登録し（FR-ECS-05）、シーンのファイル（D-ENG-59 の YAML）では、ほかのコンポーネントと同じく別のドキュメントとして書かれる |
| Scene | `Scene/Vrm/VrmSkinBinder.cpp`（FR-TOON-05 で作ったもの。足す） | — | エディタが読み込んだシーンを受け取ったとき、VRM から作ったエンティティ（メッシュとボーン）は、ふつうのエンティティとして Transform ごと受け取り、`VrmNodeReference` からメッシュと skin を VRM のアセットに結び直すだけにする。ランタイムはシーンを書かない（D-TOON-10） |
| Editor.Core | シーンの保存と読み込み（FR-EDT-09。足す） | — | VRM から作ったエンティティを、ふつうのエンティティとして Transform ごと全部シーンのファイルに書く（D-TOON-05、D-TOON-10。C# の Scene の保存の仕組み。エディタ側のデータ保持 FR-ECS-06） |
| Editor.Core | Hierarchy の ViewModel（足す） | — | ボーンのエンティティを VRM の下のツリーに並べ、選べるようにする（§4 の図） |
| Editor.Core | ギズモのコマンド（足す） | — | ボーンを選んで回転ギズモ（E）でドラッグしたとき、1 回のドラッグを 1 回の Undo にする（FR-SV-05 と同じ仕組み） |
| テスト | `Tests/Editor.Tests/Scene/PoseSerializationTests.cs` | — | エディタでポーズを付けて保存し、読み込んだあとのボーンの Transform と `VrmNodeReference` が一致することを確かめる |
| テスト | `Tests/Runtime.Tests/Scene/VrmSkinBinderTests.cpp` | — | `VrmNodeReference` を持つエンティティを受け取ったとき、メッシュと skin が VRM のアセットに結び直されることを確かめる |
| テスト | `Tests/Editor.Tests/Hierarchy/BonePoseUndoTests.cs` | — | ボーンの回転の変更が Undo で戻ることを確かめる |

- ボーンを Scene View に表示してクリックで選ぶ機能は作らない（D-SCOPE-13）。
- ポーズが変わったら、スキニング（FR-TOON-05）が変形し直す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 保存 → 読み込みでポーズが一致する | エディタでボーンにポーズを付けたシーンを保存して読み込み、全ボーンの Transform を比べる（L1。C# の xUnit。シリアライズの往復は完全一致。D-TST-04）。読み込んだシーンを統合テストでランタイムに送り、メッシュと skin が結び直されて、ランタイム側のボーンの Transform も一致することを比べる（L2） | `Build/test-results.txt` の該当行 |
| Undo できる | ViewModel テストで、回転の変更 → Undo で元の Transform に戻り、ランタイムへ戻しのメッセージが出ることを確かめる（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- スキニング（glTF の skin 変形）（FR-TOON-05）
- 移動・回転・拡大ギズモ（FR-SV-05）、Hierarchy のツリー表示と複数選択（FR-HIE-01）
- 全編集操作の Undo / Redo（FR-EDT-08）、エディタ側のデータ保持（FR-ECS-06）、シーンの保存と読み込み（FR-EDT-09）
- モデルのドラッグ配置（FR-PLC-02。VRM のエンティティを作る道筋）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. VRM をシーンに置いたときの保存の形: VRM のアセットの GUID と glTF のノードの番号をボーンのエンティティに持たせ、ボーンのエンティティはふつうのエンティティとして Transform ごと全部書く（Unity の Prefab を展開した形に近く、読み込みが単純）。エンティティを作るのも保存するのもエディタで、ランタイムはメッシュと skin を結び直すだけ（D-TOON-10）。

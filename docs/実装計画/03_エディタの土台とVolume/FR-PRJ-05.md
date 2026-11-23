# FR-PRJ-05 GUID と .meta

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節）、[02_規約](../../仕様書/基盤/02_規約.md) §3.3、§3.4、D-ENG-10〜15、D-ENG-53、D-CNV-09、D-VOL-11、決定記録（D-ENG-59。アセットの本体の形とインポータ）、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 移動やリネームのあとも GUID が変わらない（CPU テスト）。
2. 対象は、(1) エディタの Project での移動・リネーム（`.meta` も一緒に動かす）と、(2) 外部で `.meta` と一緒に移動したとき。
3. 外部で `.meta` を置き去りにした移動は、削除と新規として扱う（Unity と同じ。GUID が変わってよい）。

### 作るファイルとクラス（名前と役割だけ）

`.meta` は YAML で、書くのはエディタだけ、読むのはエディタとランタイム（D-ENG-12、D-ENG-13）。テストのデータの `.meta` は、実装者かテストのコードが書いてよい（D-ENG-74。D-ENG-13 の例外）。GUID はハイフンなし、小文字の 16 進数 32 桁、サブアセットは `{"guid", "fileID"}`（D-CNV-09。シーンや Profile の YAML の中では `{fileID: <ID>, guid: <GUID>, type: <2 か 3>}`。D-ENG-59 (A)）。対象は Scene、VolumeProfile、Material、RenderPipelineAsset、テクスチャ、メッシュ（glTF、FBX）、VRM、`.vrma`（D-ENG-53）。`fileFormatVersion` は Unity の今の `.meta` と同じ 2。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Assets/AssetGuid.cs` | `SDEngine.Editor.Core.Assets.AssetGuid` | 128bit の GUID と 32 桁の表記の変換。エンティティの GUID とは別の表で扱う（D-CNV-07） |
| Editor.Core | `Assets/MetaFile.cs` | `MetaFile` | `.meta` の読み書き（VYaml。D-ENG-15）。`fileFormatVersion: 2`、`guid`、インポータの欄（`TextureImporter`、`ModelImporter`（glTF、FBX、VRM）、`DefaultImporter`（Scene）、`NativeFormatImporter`（VolumeProfile、Material、RenderPipelineAsset。`mainObjectFileID` を持つ）。D-ENG-59、[02_規約](../../仕様書/基盤/02_規約.md)）、サブアセットの表 |
| Editor.Core | `Assets/AssetDatabase.cs` | `AssetDatabase` | `Assets/` を走査して GUID とパスの表を作る。`.meta` が無いファイルには新しい GUID で作り、GUID が重なったら後から見つけた方に振り直して Console に警告を出す。移動とリネームの API（`Move`、`Rename`）で `.meta` も一緒に動かす |
| Editor.Core | シーンと Profile の読み込み | パスの参照を GUID に直す | パスで保存した参照（Volume の Profile）を、読み込むときに GUID に置き換える（D-VOL-11）。Profile の Texture のパラメータは、アセット参照フィールドの割り当て（FR-INS-07）で GUID に替え、そこで置き換えも作る（D-EDT-33）。Mesh Filter のメッシュと Mesh Renderer のマテリアルは、初めから GUID で持つので対象にしない（FR-ECS-04、仮 ID D-ECS-10）。シーンの保存と読み込み（FR-EDT-09）で、参照を持つ型（Volume、Profile のオーバーライド）の `serializedVersion` の移行の 1 段に移す（D-ENG-59 (E)） |
| Editor.Core | `Project/ProjectViewModel.cs`（FR-PRJ-01） | リネームと移動のコマンド | `BeginRename`（F2 か右クリック > Rename で、一覧の名前をその場で編集する状態にする）、`CommitRename`（Enter）、`CancelRename`（Esc）、`MoveTo(items, folder)`（フォルダツリーか一覧のフォルダへのドロップ）。`AssetDatabase` の `Rename` と `Move` を呼ぶ。行き先に同じ名前があるときは何もせず、Console に警告を出す。Undo の対象にしない（D-EDT-18） |
| Editor | `Project/ProjectPanel.xaml(.cs)`（FR-PRJ-01） | F2、右クリック > Rename、フォルダへのドラッグ | 上のコマンドにつなぐ |
| Asset | `AssetGuid.h/.cpp`、`MetaFile.h/.cpp` | `SDEngine::Asset::AssetGuid`、`ReadMetaFile()` | `.meta` を rapidyaml で読む。rapidyaml の例外はこの関数の中で捕まえて `Result` で返す（D-ENG-14） |
| Asset | `AssetRegistry.h/.cpp` | `AssetRegistry` | 起動時に `.meta` をすべて読んで GUID からパスへの表を作る。`.meta` の無いアセットは表に載せず、警告をログに書く（ランタイムは `.meta` を書かない）。そのアセットを GUID で指す参照は「見つからない」として扱う。ファイル監視での反映はファイル監視とホットリロード（FR-PRJ-03）で足す |
| Scene、Runtime.exe | Volume の Profile | パスから GUID に替える | D-VOL-11。Profile の Texture のパラメータは FR-INS-07 で替える（D-EDT-33）。そのときは C++ の `AssetRef`（GUID と fileID）で持ち、YAML は `{fileID, guid, type: 3}`（Texture 本体の fileID は 0）で書く。前の形のパスは、ランタイムが `AssetRegistry` で GUID に引き直し、引けなければ無参照とする（D-EDT-32 (2)）。Mesh Filter と Mesh Renderer の参照は FR-ECS-04 が初めから GUID で作るので、ここでは替えない（仮 ID D-ECS-10） |
| Editor.Tests | `Assets/AssetDatabaseTests.cs`、`Assets/MetaFileTests.cs`、`Project/ProjectRenameMoveTests.cs` | xUnit | 受け入れ条件 1〜3、`.meta` が無いとき、GUID が重なったとき、画面のリネームと移動のコマンド |
| Runtime.Tests | `Asset/MetaFileTests.cpp`、`Asset/AssetRegistryTests.cpp` | doctest | エディタと同じ見本の `.meta`（`Tests/Data/Meta/`。D-TST-09）を読む。走査し直したあとの表。`.meta` が無いアセット |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1、2 (1). Project での移動・リネームで GUID が変わらない | `AssetDatabaseTests`: 一時フォルダの `Assets/` で、`AssetDatabase` の移動とリネームを行い、`.meta` が一緒に動き、GUID が同じ | `Build/test-log.txt` の xUnit の結果 |
| 2 (1). 画面の操作 | `ProjectRenameMoveTests`: `ProjectViewModel` で F2 → 名前を変えて Enter、Esc でやめる、フォルダへ `MoveTo` を行い、ファイルと `.meta` が動いて GUID が同じ。行き先に同じ名前があるときはファイルが動かず、Console の ViewModel に警告が 1 つ出る | xUnit の結果 |
| 2 (2). 外部で `.meta` と一緒に移動 | ファイルと `.meta` を外部で移動し、走査し直して GUID が同じ。C++ の `AssetRegistryTests` でも、読み直した表の GUID からのパスが新しい場所を指す | xUnit と doctest の結果 |
| 3. `.meta` を置き去りにした移動 | ファイルだけを移動し、古い GUID が消え、新しい場所に新しい GUID の `.meta` ができる | xUnit の結果 |
| （補助）`.meta` が無い、GUID が重なる | エディタは 3.5 節の扱いのとおりになり、重なったときは Console に警告が出る。ランタイムは表に載せず、警告をログに書く | 同上と doctest の結果 |
| （補助）`fileFormatVersion` と対象 | 書いた `.meta` の `fileFormatVersion` が 2。FBX は `ModelImporter`、`.vrma` にも `.meta` ができる | xUnit の結果 |

### 先に要るもの

- Project のフォルダツリーとアセット一覧（FR-PRJ-01）
- Volume Profile の保存と読み込み（FR-VOL-02）、Volume の Inspector（FR-INS-06。Profile の参照をパスから GUID に替える）
- glTF・テクスチャのインポータ（FR-PRJ-06。インポータの欄とサブアセットの表）、ログとシェーダエラーの Console 表示（FR-EDT-12）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `fileFormatVersion`: Unity の今の `.meta` と同じ 2。
2. ヘッドレスのランタイムが `.meta` の無いアセットに当たったとき: 表に載せず、警告をログに書く。そのアセットを GUID で指す参照は「見つからない」として扱う。
3. パスで保存したシーンを GUID に直す処理: FR-PRJ-05 では読み込み時の置き換えとして作り、シーンの保存と読み込み（FR-EDT-09）で移行の 1 段に移す。
4. Profile の Texture のパラメータ: ここでは替えず、アセット参照フィールドの割り当て（FR-INS-07）で GUID に替える（D-EDT-33。[FR-VOL-02](FR-VOL-02.md) の決めたこと 1）。値の形と前の形のパスの引き直しは D-EDT-32 (2)。
5. 移動とリネームの API と CPU テストは FR-PRJ-05 で作る。
6. 画面の操作（D-EDT-18）: Unity と同じ形で足す。リネームは F2 か右クリック > Rename で一覧の名前をその場で編集し、Enter で確定、Esc でやめる。移動はアセットをフォルダツリーか一覧のフォルダへドラッグする。行き先に同じ名前があるときは操作をやめて Console に警告を出す。ファイルの操作なので Undo の対象にしない（NFR-05 の範囲から外す）。
7. glTF のサブアセットの fileID（2026-11-23。D-ENG-74、D-PH-37）: Unity と同じ並びで振る。Mesh は 4300000 + 2n、Material は 2100000 + 2n（n は glTF の `meshes`、`materials` の番号）。impl/03 の `Tests/Data/Sponza/glTF/Sponza.gltf.meta` は Material が 2100000、2100002、2100004…と 2 ずつで、同じ振り方。

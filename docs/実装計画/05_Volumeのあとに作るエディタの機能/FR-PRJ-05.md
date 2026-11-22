# FR-PRJ-05 GUID と .meta

| 項目 | 内容 |
|---|---|
| まとまり | [05 Volume のあとに作るエディタの機能](../05_Volumeのあとに作るエディタの機能.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節）、[02_規約](../../仕様書/基盤/02_規約.md) §3.3、§3.4、D-ENG-10〜15、D-VOL-11、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 移動やリネームのあとも GUID が変わらない（CPU テスト）。
2. 対象は、(1) エディタの Project での移動・リネーム（`.meta` も一緒に動かす）と、(2) 外部で `.meta` と一緒に移動したとき。
3. 外部で `.meta` を置き去りにした移動は、削除と新規として扱う（Unity と同じ。GUID が変わってよい）。

### 作るファイルとクラス（名前と役割だけ）

`.meta` は YAML で、書くのはエディタだけ、読むのはエディタとランタイム（D-ENG-12、D-ENG-13）。GUID はハイフンなし、小文字の 16 進数 32 桁。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Assets/AssetGuid.cs` | `SDEngine.Editor.Core.Assets.AssetGuid` | 128bit の GUID と 32 桁の表記の変換。エンティティの GUID とは別の表で扱う（D-CNV-07） |
| Editor.Core | `Assets/MetaFile.cs` | `MetaFile` | `.meta` の読み書き（VYaml。D-ENG-15）。`fileFormatVersion`、`guid`、インポータの欄（`TextureImporter`、`ModelImporter`、`DefaultImporter`）、サブアセットの表 |
| Editor.Core | `Assets/AssetDatabase.cs` | `AssetDatabase` | `Assets/` を走査して GUID とパスの表を作る。`.meta` が無いファイルには新しい GUID で作り、GUID が重なったら後から見つけた方に振り直して Console に警告を出す。Project での移動とリネームで `.meta` も一緒に動かす |
| Editor.Core | シーンと Profile の読み込み | パスの参照を GUID に直す | パスで保存したシーンの Profile の参照を、読み込むときに GUID に直す（D-VOL-11） |
| Asset | `AssetGuid.h/.cpp`、`MetaFile.h/.cpp` | `SDEngine::Asset::AssetGuid`、`ReadMetaFile()` | `.meta` を rapidyaml で読む。rapidyaml の例外はこの関数の中で捕まえて `Result` で返す（D-ENG-14） |
| Asset | `AssetRegistry.h/.cpp` | `AssetRegistry` | 起動時に `.meta` をすべて読んで GUID からパスへの表を作り、ファイル監視で `.meta` の追加、削除、移動を反映する（[02_規約](../../仕様書/基盤/02_規約.md) §3.4） |
| Scene、Runtime.exe | Volume の Profile の参照 | パスから GUID に替える | D-VOL-11 |
| Editor.Tests | `Assets/AssetDatabaseTests.cs`、`Assets/MetaFileTests.cs` | xUnit | 受け入れ条件 1〜3、`.meta` が無いとき、GUID が重なったとき |
| Runtime.Tests | `Asset/MetaFileTests.cpp`、`Asset/AssetRegistryTests.cpp` | doctest | エディタと同じ見本の `.meta` を読む。移動のあとの表 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1、2 (1). Project での移動・リネームで GUID が変わらない | `AssetDatabaseTests`: 一時フォルダの `Assets/` で、`AssetDatabase` の移動とリネームを行い、`.meta` が一緒に動き、GUID が同じ | `Build/test-log.txt` の xUnit の結果 |
| 2 (2). 外部で `.meta` と一緒に移動 | ファイルと `.meta` を外部で移動し、走査し直して GUID が同じ。C++ の `AssetRegistryTests` でも、表の GUID からのパスが新しい場所を指す | xUnit と doctest の結果 |
| 3. `.meta` を置き去りにした移動 | ファイルだけを移動し、古い GUID が消え、新しい場所に新しい GUID の `.meta` ができる | xUnit の結果 |
| （補助）`.meta` が無い、GUID が重なる | 3.5 節の扱いのとおりになり、重なったときは Console に警告が出る | 同上 |

### 先に要るもの

- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、ファイル監視とホットリロード（FR-PRJ-03）
- Volume Profile の保存と読み込み（FR-VOL-02）、Volume の Inspector（FR-INS-06。Profile の参照をパスから GUID に替える）
- glTF・テクスチャのインポータ（FR-PRJ-06。インポータの欄とサブアセットの表）、ログとシェーダエラーの Console 表示（FR-EDT-12）

### 確認したいこと（決まるまで作業の計画に書かない）

1. `fileFormatVersion` の値。おすすめ: Unity の今の `.meta` と同じ 2。
2. Project での移動とリネームの画面の操作（Project のフォルダツリーとアセット一覧（FR-PRJ-01）の要件に無い）。おすすめ: API と CPU テストは FR-PRJ-05 で作り、画面の操作（F2 のリネーム、フォルダへのドラッグ）を Unity と同じ形で足すかを利用者に決めてもらう。
3. ヘッドレスのランタイムが `.meta` の無いアセットに当たったとき（ランタイムは `.meta` を書かない）。おすすめ: 表に載せず、警告をログに書く。そのアセットを GUID で指す参照は「見つからない」として扱う。
4. パスで保存したシーンを GUID に直す処理を、シーンの `schemaVersion` の移行（シーンの保存と読み込み、FR-EDT-09）として作るか。おすすめ: FR-PRJ-05 では読み込み時の置き換えとして作り、FR-EDT-09 で移行の 1 段に移す。
5. Profile の Texture のパラメータを、ここで GUID に替えるか（[FR-VOL-02](../04_VolumeのコアとInspector/FR-VOL-02.md) の確認したいこと 1）。おすすめ: 替える。

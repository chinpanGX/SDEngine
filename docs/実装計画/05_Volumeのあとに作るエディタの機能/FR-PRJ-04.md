# FR-PRJ-04 アセットの新規作成

| 項目 | 内容 |
|---|---|
| まとまり | [05 Volume のあとに作るエディタの機能](../05_Volumeのあとに作るエディタの機能.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節、S-06）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 作った直後に Inspector で編集できる。
2. ViewModel と統合のテスト: Create の直後に、(a) 作ったアセットが選択され、(b) Inspector の ViewModel にそのアセットのプロパティが並び、(c) プロパティを 1 つ変えて保存し、読み込み直して値が完全一致する。

### 作るファイルとクラス（名前と役割だけ）

作るのは Scene、Volume Profile（`.volumeprofile`）、Material の 3 種。右クリック > Create と、Project の `+ Create` から出す。JSON はエディタが書くので、ランタイムが止まっていても作れる（3.5 節、U-12）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Assets/AssetFactory.cs` | `SDEngine.Editor.Core.Assets.AssetFactory` | 種類ごとの初期の中身（`schemaVersion` を持つ JSON）を書く |
| Editor.Core | `Project/CreateAssetViewModel.cs` | `CreateAssetViewModel` | Create のメニューとコマンド。作ったら、そのアセットを選び、Inspector に出す |
| Editor | Project の右クリックのメニューと `+ Create` | WPF のビュー | `CreateAssetViewModel` につなぐ |
| Editor.Tests | `Project/CreateAssetViewModelTests.cs` | xUnit | (a)〜(c) |
| 統合テスト | 作成 → 編集 → 保存 → 読み込み（L2-i） | xUnit | ランタイムに接続した状態でも同じ結果になる |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 作った直後に Inspector で編集できる | 下の 2 の (b)、(c) で確かめる | 下と同じ |
| 2 (a). 作ったアセットが選択される | `CreateAssetViewModelTests`: 3 種それぞれで、Create の直後の選択がそのアセット | `Build/test-log.txt` の xUnit の結果 |
| 2 (b). Inspector の ViewModel にプロパティが並ぶ | 同上。Inspector の ViewModel の項目が、その種類の型情報の項目と一致する | 同上 |
| 2 (c). 1 つ変えて保存し、読み込み直して完全一致 | 同上と統合テスト | 同上 |

### 先に要るもの

- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、Hierarchy・Scene View・Inspector の選択共有（FR-EDT-10）
- Volume Profile の保存と読み込み（FR-VOL-02）、Volume の Inspector（FR-INS-06）
- Material（Lit）の Inspector（FR-INS-08。確認したいこと 1）
- GUID と .meta（FR-PRJ-05）は、このあと。作ったアセットの `.meta` は FR-PRJ-05 で作るようになる

### 確認したいこと（決まるまで作業の計画に書かない）

1. Material の (b)、(c)。Material（Lit）の Inspector（FR-INS-08）は「PBR ライティングと影」のまとまりで、このまとまりより後にある。おすすめ: Scene と Volume Profile はここで確かめ、Material の (b)、(c) は FR-INS-08 のあとに確かめて、それまで状態の補足に保留の理由を書く。
2. Scene のアセットの (b)、(c) で、Inspector に何を並べるか（Scene のアセットに Inspector で編集するプロパティが決まっていない）。おすすめ: 利用者に決めてもらう。案は、Scene は Inspector に名前とパスだけを出し、(b)、(c) は Volume Profile と Material で確かめる。
3. 初期の名前と中身。おすすめ: Unity と同じ名前（New Scene、New Volume Profile、New Material）で、作った直後に名前を編集できる状態にする。Volume Profile は空、Scene は Unity の新しいシーンと同じく Main Camera と Directional Light を持つ。
4. Scene のファイルの拡張子（どの文書にも決まっていない）。シーンの保存と読み込み（FR-EDT-09）と同じ問い。おすすめ: `.scene`。
5. アセットの作成を Undo の対象にするか（ファイルの操作）。おすすめ: Unity と同じく対象にしない。「エディタ編集の Undo 可能性」（NFR-05）の範囲から外すことを、利用者に確かめる。

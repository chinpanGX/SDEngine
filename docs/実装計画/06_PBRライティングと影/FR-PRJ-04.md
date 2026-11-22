# FR-PRJ-04 アセットの新規作成

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節、S-06）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2、D-PH-14（Material（Lit）の Inspector（FR-INS-08）のあとに置く）、決定記録（D-ENG-59、D-ENG-60）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 作った直後に Inspector で編集できる。
2. ViewModel と統合のテスト: Create の直後に、(a) 作ったアセットが選択され、(b) Inspector の ViewModel にそのアセットのプロパティが並び、(c) プロパティを 1 つ変えて保存し、読み込み直して値が完全一致する。

### 作るファイルとクラス（名前と役割だけ）

作るのは Scene（`.scene`）、Volume Profile（`.volumeprofile`）、Material（`.mat`。D-ENG-60）の 3 種。中身はどれも Unity と同じ YAML（D-ENG-59）。右クリック > Create と、Project の `+ Create` から出す。ファイルはエディタが書くので、ランタイムが止まっていても作れる（3.5 節、U-12）。このまとまりの位置（D-PH-14）では、Volume の Inspector（FR-INS-06）、Material（Lit）の Inspector（FR-INS-08）、GUID と .meta（FR-PRJ-05）がそろっているので、3 種とも、作るときに `.meta` も書き、作った直後に Inspector で編集できる。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Assets/AssetFactory.cs` | `SDEngine.Editor.Core.Assets.AssetFactory` | 種類ごとの初期の中身（Unity と同じ YAML。版はドキュメントごとの `serializedVersion`。D-ENG-59）と `.meta`（Scene は `DefaultImporter`、Volume Profile と Material は `NativeFormatImporter` で `mainObjectFileID` を持つ）を書く。Volume Profile は空（主のオブジェクト `&11400000` だけで、`components` が空）、Scene は Unity の新しいシーンと同じく Main Camera と Directional Light を持つ（GameObject とコンポーネントを別のドキュメントにする）。Material は Lit の既定値（`--- !u!21 &2100000`、`m_Shader` は内蔵の Lit の固定 GUID、`m_SavedProperties` に URP の Lit のプロパティ名。D-ENG-60） |
| Editor.Core | `Project/CreateAssetViewModel.cs` | `CreateAssetViewModel` | Create のメニューとコマンド。初期の名前は Unity と同じ（New Scene、New Volume Profile、New Material）。作ったら、そのアセットを選び、名前を編集できる状態にして、Inspector に出す。作成は Undo の対象にしない |
| Editor | Project の右クリックのメニューと `+ Create` | WPF のビュー | `CreateAssetViewModel` につなぐ |
| Editor.Tests | `Project/CreateAssetViewModelTests.cs` | xUnit | (a)〜(c)、初期の名前と中身 |
| 統合テスト | 作成 → 編集 → 保存 → 読み込み（L2-i） | xUnit | ランタイムに接続した状態でも同じ結果になる |

- Scene のアセットは、Inspector に名前とパスだけを出し、編集するプロパティを持たない（D-EDT-18）。Scene は (a) と、作ったファイルの中身（Main Camera と Directional Light）を確かめ、(b)、(c) は Volume Profile と Material で確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 作った直後に Inspector で編集できる | 下の 2 の (b)、(c) で確かめる | 下と同じ |
| 2 (a). 作ったアセットが選択される | `CreateAssetViewModelTests`: 3 種それぞれで、Create の直後の選択がそのアセットで、`.meta` ができている | `Build/test-log.txt` の xUnit の結果 |
| 2 (b). Inspector の ViewModel にプロパティが並ぶ | 同上。Volume Profile と Material で、Inspector の ViewModel の項目が、その種類の型情報の項目と一致する。Scene は、名前とパスだけが出ることを確かめる（D-EDT-18） | 同上 |
| 2 (c). 1 つ変えて保存し、読み込み直して完全一致 | 同上と統合テスト（Volume Profile と Material。Scene は編集するプロパティを持たないので対象にしない。D-EDT-18） | 同上 |

### 先に要るもの

- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、Hierarchy・Scene View・Inspector の選択共有（FR-EDT-10）
- GUID と .meta（FR-PRJ-05）、シーンの保存と読み込み（FR-EDT-09）
- Volume Profile の保存と読み込み（FR-VOL-02）、Volume の Inspector（FR-INS-06）
- Material（Lit）の Inspector（FR-INS-08）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Material の (b)、(c) も、この要件で確かめる。D-PH-14 でこの要件を Material（Lit）の Inspector（FR-INS-08）のあとに移したので、保留にしない。
2. 初期の名前は Unity と同じ（New Scene、New Volume Profile、New Material）で、作った直後に名前を編集できる状態にする。Volume Profile は空、Scene は Unity の新しいシーンと同じく Main Camera と Directional Light を持つ。
3. Scene のファイルの拡張子は `.scene`（シーンの保存と読み込み（FR-EDT-09）と同じ）。Material は `.mat` で、中身は D-ENG-60 の形にする。
4. アセットの作成は、Unity と同じく Undo の対象にしない。「エディタ編集の Undo 可能性」（NFR-05）の範囲から外すことを、仕様書に書く。
5. Scene のアセットの Inspector（D-EDT-18）: 名前とパスだけを出す。(b)、(c) は Volume Profile と Material で確かめる。

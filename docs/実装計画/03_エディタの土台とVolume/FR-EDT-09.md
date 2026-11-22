# FR-EDT-09 シーンの保存と読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の型情報の節と 3.4 節（`CaptureFrame`）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) 3.4 節、決定記録（D-ENG-59。YAML と `serializedVersion`）、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 保存 → 読み込みの往復で差分がない（機械判定）。
2. エディタが保存したシーンをランタイムが単体で読んだ絵と、エディタに接続して描いた絵が、D-TST-04 の「画像テスト（決定的なパス、同じマシン）」の許容値（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で一致する（同じマシン、同じ解像度。ギズモ、グリッド、Stats などエディタ用の表示は描かない）。
3. 移行: 型の `serializedVersion` を上げるたびに、1 つ前の版の見本ファイルを `Tests/` に置き、読み込み → 移行 → 保存の結果が、期待のファイルと完全一致する（C# の L1）。
4. 最初の版では、テスト用の古い版（0 → 1）で移行の仕組みを確かめる。
5. リポジトリのテストシーンが現行の版である（L1）。
6. ランタイムは古い版を読んだらエラーで終わる（L1）。


### 作るファイルとクラス（名前と役割だけ）

シーンのファイルの拡張子は `.scene`（中身は Unity と同じ YAML。形は FR-ECS-06。D-ENG-59）。`.meta` のインポータは `DefaultImporter`（D-ENG-59）。デモのシーンは `Assets/Scenes/`（D-ENG-52）。テストシーンは `Tests/Scenes/<名前>.scene` に置き、中身は同じ形にする（D-ENG-59 (E)）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Data/SceneDocument.cs`（FR-ECS-06 で作ったものに足す） | `SDEngine.Editor.Core.Data.SceneDocument` | 開いているシーン。FR-ECS-06 の `FilePath`、`DisplayName`、`IsDirty`（変更の通知で真）を使い、保存先を変える `SetFilePath(path)` と、保存のあとの `MarkSaved()` の呼び出しをここでつなぐ。名前の無いシーン（New Scene の直後）は `FilePath` が null。別のクラスは作らない |
| Editor.Core | `Scene/SceneSerializer.cs` | `SceneSerializer` | シーンのファイル（YAML）の読み書き（FR-ECS-06 の `SceneYaml` を広げる）。版はドキュメントごとの `serializedVersion`（D-ENG-59 (E)）。すべてのフィールドを明示して書く。エンティティは GameObject の `m_EntityGuid`（U-04）、アセットの参照は `{fileID: <ID>, guid: <GUID>, type: <2 か 3>}`（D-ENG-59 (A)）で書く |
| Editor.Core | `Scene/SceneMigrator.cs` | `SceneMigrator` | 古い版を 1 段ずつ現行の版に移す。移行は型ごと（ドキュメントの `serializedVersion` ごと）に、エディタだけで行う（D-ENG-59 (E)）。GUID と .meta（FR-PRJ-05）の読み込み時のパスから GUID への置き換えを、移行の 1 段に移す |
| Editor.Core | `Scene/SaveService.cs` | `SaveService` | 保存の操作で、シーンと未保存のアセット（Profile、Material）をすべて書く。名前の無いシーンの Save は保存先を聞く |
| Editor.Core | `Scene/UnsavedChangesGuard.cs` | `UnsavedChangesGuard` | 終了時の保存確認（Save、Don't Save、Cancel の 3 つ）。未保存のアセットも含める |
| Editor | タイトルの `*`、終了時の確認の画面、File メニュー（New Scene、Open Scene、Save、Save As） | WPF のビュー | 上の ViewModel につなぐ。File メニューはメニュー・ツールバー・ステータスバー（FR-EDT-05）に足す。Ctrl+S のキーは Unity 互換のショートカット（FR-EDT-07）でつなぐ |
| EditorLink | `CaptureFrame` の受け口 | `CaptureFrame{viewId, path, editorOverlay}`（D-EDT-16） | 次のフレームを、`editorOverlay` が false ならエディタ用の表示を消して、`path` に PNG で書く |
| Scene | シーンの読み込み（FR-ECS-06 の `LoadSceneYaml`） | 現行の版だけを読む | どれかのドキュメントの `serializedVersion` が、その型の現行の版でなければエラーで終える |
| Editor.Tests | `Scene/SceneSerializerTests.cs`、`Scene/SceneMigratorTests.cs`、`Scene/TestScenesVersionTests.cs`、`Scene/SaveServiceTests.cs` | xUnit | 受け入れ条件 1、3、4、5。名前の無いシーンの保存と終了時の確認の選択肢 |
| Runtime.Tests | `Scene/SceneLoaderTests.cpp` | doctest | 受け入れ条件 6 |
| 統合テスト | 接続して描いた絵の取り出し（L2-i） | xUnit | 受け入れ条件 2。GPU を使って Runtime.exe を起動する（D-TST-10） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 往復で差分がない | `SceneSerializerTests`: 全種類のコンポーネント、親子と並び順、アセットの参照を持つシーンを保存して読み込み直し、データとファイルのバイト列が一致する | `Build/test-log.txt` の xUnit の結果 |
| 2. 単体で読んだ絵と接続して描いた絵が一致 | 統合テストで、エディタが保存したシーンを接続したランタイムで描き、`CaptureFrame{viewId, path, editorOverlay: false}` で画像に書く。同じシーンを、ヘッドレス実行と画像比較 CLI（FR-TST-01）で同じ解像度で描き、`--compare` でその画像と D-TST-04 の許容値で比べる | `Build/test-results.txt` の L2 の行、2 枚と差分の画像 |
| 3、4. 移行 | `SceneMigratorTests`: `Tests/` の、テスト用の型の `serializedVersion` が 0 の見本を読み込み → 移行 → 保存し、期待のファイルと完全一致 | xUnit の結果 |
| 5. テストシーンが現行の版 | `TestScenesVersionTests`: リポジトリのテストシーン（`Tests/Scenes/`）とデモのシーン（`Assets/Scenes/`）の すべてのドキュメントの `serializedVersion` が、その型の現行の版 | 同上 |
| 6. ランタイムは古い版でエラー | `SceneLoaderTests`: 古い版のシーンを読むと失敗が返り、Runtime.exe はエラーで終わる | `Build/test-log.txt` の doctest の結果 |

### 先に要るもの

- GUID と .meta（FR-PRJ-05）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04。受け入れ条件 2）
- エディタ側のデータ保持（FR-ECS-06）、シーン全体送信と差分同期（FR-EDT-14）、メニュー・ツールバー・ステータスバー（FR-EDT-05）
- Volume Profile の保存と読み込み（FR-VOL-02。未保存のアセットの書き出し）、ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. シーンのファイルの拡張子: `.scene`。テストシーンも `Tests/Scenes/<名前>.scene`（D-ENG-59 (E) で `<名前>.json` を置き換えた）。
2. 接続して描いた絵の取り出し: エディタ用の表示を消して次のフレームを画像に書かせる要求は、D-EDT-16 の `CaptureFrame{viewId, path, editorOverlay}` を使う（21 に書いてある）。
3. File メニューと終了時の確認: Unity と同じく、New Scene、Open Scene、Save、Save As を置き、名前の無いシーンの Save は保存先を聞く。終了時の確認は Save、Don't Save、Cancel の 3 つ。
- 並びの問題（D-PH-16）: この要件をランタイム画像の Scene View 表示（FR-SV-01）のあとに移したので、`CaptureFrame{viewId, …}` はそのビューを指せる。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. `SceneDocument` は FR-ECS-06 の `Data/SceneDocument.cs` の 1 つにし、この要件は保存先と保存の操作を足すだけにする（`Scene/SceneDocument.cs` は作らない）。タイトルの `*` は `IsDirty` から出す。

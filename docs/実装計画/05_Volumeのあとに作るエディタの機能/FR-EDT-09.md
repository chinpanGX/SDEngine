# FR-EDT-09 シーンの保存と読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [05 Volume のあとに作るエディタの機能](../05_Volumeのあとに作るエディタの機能.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の型情報の節、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) 3.4 節、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 保存 → 読み込みの往復で差分がない（機械判定）。
2. エディタが保存したシーンをランタイムが単体で読んだ絵と、エディタに接続して描いた絵が、D-TST-04 の「画像テスト（決定的なパス、同じマシン）」の許容値（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で一致する（同じマシン、同じ解像度。ギズモ、グリッド、Stats などエディタ用の表示は描かない）。
3. 移行: シーン JSON の版を上げるたびに、1 つ前の版の見本ファイルを `Tests/` に置き、読み込み → 移行 → 保存の結果が、期待のファイルと完全一致する（C# の L1）。
4. 最初の版では、テスト用の古い版（0 → 1）で移行の仕組みを確かめる。
5. リポジトリのテストシーンが現行の版である（L1）。
6. ランタイムは古い版を読んだらエラーで終わる（L1）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Scene/SceneDocument.cs` | `SDEngine.Editor.Core.Scene.SceneDocument` | 開いているシーン。編集で未保存マーク（*）を付ける |
| Editor.Core | `Scene/SceneSerializer.cs` | `SceneSerializer` | シーン JSON の読み書き。`schemaVersion` を持ち、すべてのフィールドを明示して書く。エンティティは GUID（U-04）、アセットの参照は GUID で書く |
| Editor.Core | `Scene/SceneMigrator.cs` | `SceneMigrator` | 古い版を 1 段ずつ現行の版に移す。移行はエディタだけで行う |
| Editor.Core | `Scene/SaveService.cs` | `SaveService` | 保存の操作（Ctrl+S）で、シーンと未保存のアセット（Profile、Material）をすべて書く |
| Editor.Core | `Scene/UnsavedChangesGuard.cs` | `UnsavedChangesGuard` | 終了時の保存確認。未保存のアセットも含める |
| Editor | タイトルの `*`、終了時の確認の画面、File メニュー | WPF のビュー | 上の ViewModel につなぐ |
| Scene | シーンの読み込み | 現行の版だけを読む | 古い版はエラーで終える |
| Editor.Tests | `Scene/SceneSerializerTests.cs`、`Scene/SceneMigratorTests.cs`、`Scene/TestScenesVersionTests.cs` | xUnit | 受け入れ条件 1、3、4、5 |
| Runtime.Tests | `Scene/SceneLoaderTests.cpp` | doctest | 受け入れ条件 6 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 往復で差分がない | `SceneSerializerTests`: 全種類のコンポーネント、親子と並び順、アセットの参照を持つシーンを保存して読み込み直し、データとファイルのバイト列が一致する | `Build/test-log.txt` の xUnit の結果 |
| 2. 単体で読んだ絵と接続して描いた絵が一致 | エディタが保存したシーンを、ヘッドレス実行と画像比較 CLI（FR-TST-01）で描いた画像と、エディタに接続したランタイムで同じ解像度、エディタ用の表示なしで描いた画像を、D-TST-04 の許容値で比べる | `Build/test-results.txt` の L2 の行、2 枚と差分の画像 |
| 3、4. 移行 | `SceneMigratorTests`: `Tests/` の版 0 の見本を読み込み → 移行 → 保存し、期待のファイルと完全一致 | xUnit の結果 |
| 5. テストシーンが現行の版 | `TestScenesVersionTests`: リポジトリのテストシーンの `schemaVersion` がすべて現行の版 | 同上 |
| 6. ランタイムは古い版でエラー | `SceneLoaderTests`: 古い版のシーンを読むと失敗が返り、Runtime.exe はエラーで終わる | `Build/test-log.txt` の doctest の結果 |

### 先に要るもの

- GUID と .meta（FR-PRJ-05）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04。受け入れ条件 2）
- エディタ側のデータ保持（FR-ECS-06）、シーン全体送信と差分同期（FR-EDT-14）、Unity 互換のショートカット（FR-EDT-07）、メニュー・ツールバー・ステータスバー（FR-EDT-05）
- Volume Profile の保存と読み込み（FR-VOL-02。未保存のアセットの書き出し）、ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 確認したいこと（決まるまで作業の計画に書かない）

1. シーンのファイルの拡張子（どの文書にも決まっていない）。アセットの新規作成（FR-PRJ-04）と同じ問い。おすすめ: `.scene`。
2. 接続して描いた絵を取り出す方法（受け入れ条件 2）。おすすめ: エディタからランタイムへ、エディタ用の表示を消して次のフレームを画像に書かせる要求を足す。メッセージを足すので、先に [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) に書く。
3. 名前の無いシーンの保存と、File メニューの項目と終了時の確認の選択肢。おすすめ: Unity と同じく、New Scene、Open Scene、Save、Save As を置き、名前の無いシーンの Save は保存先を聞く。終了時の確認は Save、Don't Save、Cancel の 3 つ。

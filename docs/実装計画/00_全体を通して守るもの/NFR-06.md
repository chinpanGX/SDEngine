# NFR-06 RunTests.bat による一括検証

| 項目 | 内容 |
|---|---|
| まとまり | [00 全体を通して守るもの](../00_全体を通して守るもの.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[41_非機能](../../仕様書/品質/41_非機能.md) §2）、[40_検証](../../仕様書/品質/40_検証.md) §3.2、§3.5、§3.6、D-TST-02、D-ENG-36、D-ENG-44、D-ENG-51、[build-and-test](../../rules/build-and-test.md)、[batch-files](../../rules/batch-files.md)、今の `Tests/RunTests.bat` から作った。

要件: ツールの呼び出し 1 回（RunTests.bat）で L0〜L2 の検証が終わる。

### 受け入れ条件（仕様書のまま）

1. `Tests/RunTests.bat` 1 回で L0〜L2 が実行され、結果が 1 つのテキストに出る。
2. UI 自動化と統合テストも含める。
3. 対話のデスクトップが無いときは、その部分を理由付きの SKIP にする（[40_検証](../../仕様書/品質/40_検証.md) §3.2）。

### 今あるもの（2026-11-22 の `Tests/RunTests.bat`）

- L0: C++ の NuGet の復元、Runtime.Tests と Runtime.exe のビルド（ビルドの時間を結果に書く。D-ENG-36）、自分のコードの警告の数（D-ENG-44）、Editor.Tests と Editor.exe のビルド。
- L1: doctest、Runtime.exe の起動（終了コード 0）、xUnit。ビルドに失敗したら古い exe を回さず SKIP（FAIL に数える）。
- L2: 「not implemented yet (FR-TST-01)」の SKIP だけ。
- 結果は `Build/test-results.txt`、全ログは `Build/test-log.txt`。終了コードは 0（すべて通る）、1（失敗）、2（ビルドの環境が無い）。

### 作るファイルとクラス（名前と役割だけ）

`Tests/RunTests.bat` に、次の節を、それを作る要件のときに足す。`.bat` は ASCII だけで書く（[batch-files](../../rules/batch-files.md)）。

| 節 | 作る要件（まとまり） | 中身 |
|---|---|---|
| 環境 | 「動作環境」（NFR-01） | OS のビルド番号と `RaytracingTier` を結果の先頭に出す |
| Runtime.exe と Debug Layer | 「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01。01） | `Runtime.exe --frames 3 --debug-layer`（D-ENG-51） |
| L2 画像テスト | 「ヘッドレス実行と画像比較 CLI」（FR-TST-01。02） | テストシーンを描いて比べる。承認待ちの数、GOLDEN-STALE、決定性（NFR-03） |
| 許容値のハッシュ | 「許容値と golden の変更履歴」（FR-TST-05） | L1 のハッシュの検査 |
| L2 統合テスト（L2-i） | 「エディタとランタイムのプロセス分離」（FR-EDT-01）からの通信の要件。03 | `--null-render` の Runtime.exe を起動する C# の xUnit のテスト（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節） |
| L2 UI 自動化 | 「ランタイム接続の管理と状態表示」（FR-EDT-13）など、UI を通す要件。03 | `Tests/Editor.UiTests/`（FlaUI、xUnit）。対話のデスクトップが無ければ理由付きの SKIP |
| 毎フレームのヒープ確保 | NFR-11 | Release で判定、Debug は参考 |
| 性能 | NFR-07 | GPU フレーム時間。基準機でなければ記録して SKIP |
| 資材の検査 | 「資材のライセンスとクレジットの明記」（FR-AST-02）、NFR-08 | `Tests/` の検査スクリプト（L1） |
| 結果の最後 | この要件 | PASS、FAIL、SKIP の数を別々に出す。SKIP は合格に数えない（[40_検証](../../仕様書/品質/40_検証.md) §3.5）。L2 ができたら「L0 and L1 only」の文を外す |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 1 回で L0〜L2、結果が 1 つのテキスト | `Tests\RunTests.bat Debug` と `Tests\RunTests.bat Release` を 1 回ずつ回し、L0、L1、L2 の行がすべて 1 つの結果に出る | `Build/test-results.txt` |
| 2. UI 自動化と統合テストを含む | 結果に L2 の UI 自動化と統合テストの行がある | 同上 |
| 3. 対話のデスクトップが無いときは理由付きの SKIP | 対話のデスクトップの無い実行（例: スケジューラからの無人実行）で回し、UI 自動化の行が理由付きの `[SKIP]` になる | 同上 |
| （仕組み）失敗を見逃さない | わざと壊したテストで FAIL と終了コード 1 になる（[project-structure](../../project-structure.md) §7 の 4 と同じ確かめ方）。節を足したときに行う | `Build/test-results.txt`、終了コード |

### いつから、どう守り続けるか

- 始まり: もう L0 と L1 がある（2026-11-20）。L2 は FR-TST-01（02）から、統合テストと UI 自動化は 03 から加わる。
- 続け方: どの要件でも、完了を宣言する前に `RunTests.bat` の結果を出す（[build-and-test](../../rules/build-and-test.md)）。新しい種類の検査は、上の表のとおり `RunTests.bat` に足し、別のコマンドにしない。

### 先に要るもの

- 無し（今ある `RunTests.bat` を広げる）。各節は上の表の要件が先に要る。

### 確認したいこと（決まるまで作業の計画に書かない）

1. 完了の根拠として、どの構成で回すか。`RunTests.bat` は構成を 1 つ受け取る。D-ENG-51 は Runtime.exe の確認を両方の構成で行うとし、NFR-11 は Release で判定する。おすすめ: 要件の完了の前に、Debug と Release の両方で回し、両方の結果を出す。
2. 対話のデスクトップが無いことの判定の仕方。おすすめ: UI 自動化のテストの側で判定し（入力のデスクトップを開けるかとセッションが対話型かを調べる）、SKIP の理由を結果に出す。

# NFR-06 RunTests.bat による一括検証

| 項目 | 内容 |
|---|---|
| まとまり | [00 全体を通して守るもの](../00_全体を通して守るもの.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[41_非機能](../../仕様書/品質/41_非機能.md) §2）、[40_検証](../../仕様書/品質/40_検証.md) §3.2、§3.5、§3.6、D-TST-02、D-ENG-36、D-ENG-44、D-ENG-51、D-TST-09、D-TST-10、D-AST-10、[build-and-test](../../rules/build-and-test.md)、[batch-files](../../rules/batch-files.md)、今の `Tests/RunTests.bat` から作った。

要件: ツールの呼び出し 1 回（RunTests.bat）で L0〜L2 の検証が終わる。

### 受け入れ条件（仕様書のまま）

1. `Tests/RunTests.bat` 1 回で L0〜L2 が実行され、結果が 1 つのテキストに出る。
2. UI 自動化と統合テストも含める。
3. 対話のデスクトップが無いときは、その部分を理由付きの SKIP にする（[40_検証](../../仕様書/品質/40_検証.md) §3.2）。

### 今あるもの（2026-12-01 の `Tests/RunTests.bat`）

- L0: C++ の NuGet の復元、Runtime.Tests と Runtime.exe のビルド（ビルドの時間を結果に書く。D-ENG-36）、自分のコードの警告（D-ENG-44）、Editor.Tests、Editor.exe、Editor.UiTests、Editor.Windows.Tests のビルド。
- L1: doctest（`RequiresSponza`、`RequiresPix`、`RequiresHdrOutput` のスイートは除いて別に回し、満たさないときは理由付きの SKIP）、furnace、taa-stability、資材の台帳（`Tests/Check-Licenses.ps1`。NFR-08）、ソースの大きさ、数学の置き場所、`Runtime.exe --frames 3 --debug-layer`、xUnit、Windows の C# のテスト。ビルドに失敗したら古い exe を回さず SKIP（FAIL に数える）。
- L2: デモの実行、UI 自動化と統合テスト（`Tests/Editor.UiTests/`。2 つ目の引数で絞り、`none` なら SKIP）、画像テスト（`--debug-layer --gpu-validation`）、承認待ちの数、GOLDEN-STALE、決定性（NFR-03）、パスの GPU 時間、バリアの比較とフレーム時間の比（FR-RG-07）、アップスケーラ（FR-RND-08）。3 つ目の引数 `noimages` で画像テストを SKIP にする（D-PH-51）。
- 結果は `Build/test-results.txt`、全ログは `Build/test-log.txt`。SKIP の数は `[INFO] L2 GOLDEN-STALE: ..., SKIP: L1 .., L2 ..` の行に出る。終了コードは 0（すべて通る）、1（失敗）、2（ビルドの環境が無い）。

### 作るファイルとクラス（名前と役割だけ）

`Tests/RunTests.bat` に、次の節を、それを作る要件のときに足す。「ある」と書いた節は、もうある。使う（足すのは、新しいテストやシーンの行だけ）。`.bat` は ASCII だけで書く（[batch-files](../../rules/batch-files.md)）。

| 節 | 作る要件（まとまり） | 中身 |
|---|---|---|
| 環境 | 「動作環境」（NFR-01） | OS のビルド番号と `RaytracingTier`（`--print-environment`）を結果の先頭に出す |
| Runtime.exe と Debug Layer | 「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01。01） | ある。`Runtime.exe --frames 3 --debug-layer`（D-ENG-51） |
| L2 画像テスト | 「ヘッドレス実行と画像比較 CLI」（FR-TST-01。01） | ある。マニフェストのシーンを `Runtime.exe --compare` で描いて比べる。承認待ちの数、GOLDEN-STALE、決定性（NFR-03） |
| 許容値のハッシュ | 「許容値と golden の変更履歴」（FR-TST-05。FR-TST-01 のとき） | ある。L1 のハッシュの検査（doctest の `TolerancesHashTests.cpp`） |
| L2 統合テスト（L2-i） | 「エディタとランタイムのプロセス分離」（FR-EDT-01）からの通信の要件。03 | ある。`Tests/Editor.UiTests/`（D-TST-09）の xUnit のテスト。Runtime.exe は `--null-render` で起動する。描いた結果を確かめる統合テストは GPU と Debug Layer を有効にして起動し、GPU が使えなければ理由付きの SKIP（D-TST-10。[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節） |
| L2 UI 自動化 | 「ランタイム接続の管理と状態表示」（FR-EDT-13）など、UI を通す要件。03 | ある。`Tests/Editor.UiTests/`（FlaUI、xUnit）。対話のデスクトップが無いことはテストの側で判定し、理由付きの SKIP（決めたことの 2） |
| 毎フレームのヒープ確保 | NFR-11 | `RunTests.bat` には足さない。まとまりの終わりに、専用のスクリプトが Release の Runtime.exe で判定する（D-TST-24。[NFR-11](NFR-11.md)） |
| 性能 | NFR-07 | `RunTests.bat` には足さない。まとまりの終わりに、専用のスクリプトが Release の Runtime.exe で判定する（D-TST-24。[NFR-07](NFR-07.md)） |
| 資材の検査 | 「資材のライセンスとクレジットの明記」（FR-AST-02。07）と NFR-08 | NFR-08 の台帳の検査（`Tests/Check-Licenses.ps1`）はある。`Tests/` の検査（L1）。FR-AST-02 の 4 つの検査と、NFR-08 の台帳の検査は別の検査にする（D-AST-10） |
| 結果の最後 | この要件 | ある。PASS、FAIL、SKIP を別々に出す。SKIP は合格に数えない（[40_検証](../../仕様書/品質/40_検証.md) §3.5） |

- `RunTests.bat` の全体は、まとまりの終わり（`main` にマージする前）に回す。Debug は `RunTests.bat Debug "" noimages`、Release は `RunTests.bat Release none noimages`（[build-and-test](../../rules/build-and-test.md) の表。D-PH-51）。要件ごとの動作検証では回さない（D-PH-50）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 1 回で L0〜L2、結果が 1 つのテキスト | `Tests\RunTests.bat Debug` を回し、L0、L1、L2 の行がすべて 1 つの結果に出る。まとまりの終わりの 2 回（D-PH-51）でも、結果は 1 つのテキストに出る | `Build/test-results.txt` |
| 2. UI 自動化と統合テストを含む | 結果に L2 の UI 自動化と統合テストの行がある | 同上 |
| 3. 対話のデスクトップが無いときは理由付きの SKIP | 対話のデスクトップの無い実行（例: スケジューラからの無人実行）で回し、UI 自動化の行が理由付きの `[SKIP]` になる | 同上 |
| （仕組み）失敗を見逃さない | わざと壊したテストで FAIL と終了コード 1 になる（[project-structure](../../project-structure.md) §7 の 4 と同じ確かめ方）。節を足したときに行う | `Build/test-results.txt`、終了コード |

### いつから、どう守り続けるか

- 始まり: もう L0 と L1 がある（2026-11-20）。L2 の画像テストは FR-TST-01（01 の最後）から、統合テストと UI 自動化は 03 から加わる。
- 続け方: 要件ごとの完了の前には、関係するプロジェクトのビルドと受け入れ条件のテストだけを Debug で回す（D-PH-50）。`RunTests.bat` の全体は、まとまりの終わりに回す（[build-and-test](../../rules/build-and-test.md) の表。D-PH-51）。新しい種類の検査は、上の表のとおり `RunTests.bat` に足し、別のコマンドにしない。例外は、性能（NFR-07）と毎フレームのヒープ確保（NFR-11）で、まとまりの終わりの専用のスクリプトで判定する（D-TST-24）。

### 先に要るもの

- 無し（今ある `RunTests.bat` を広げる）。各節は上の表の要件が先に要る。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 完了の根拠として、要件の完了の前に Debug と Release の両方で回し、両方の結果を出す。
   - 2026-12-01 の追記: 要件ごとの完了の根拠は、受け入れ条件のテストの結果にした（D-PH-50）。`RunTests.bat` の全体は、まとまりの終わりに回す（D-PH-51）。
2. 対話のデスクトップが無いことは、UI 自動化のテストの側で判定し（入力のデスクトップを開けるかと、セッションが対話型かを調べる）、SKIP の理由を結果に出す。

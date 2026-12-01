# NFR-02 Debug Layer エラー 0

| 項目 | 内容 |
|---|---|
| まとまり | [00 全体を通して守るもの](../00_全体を通して守るもの.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[41_非機能](../../仕様書/品質/41_非機能.md) §2）、[40_検証](../../仕様書/品質/40_検証.md) §3.1、D-TST-01、D-ENG-51、D-EDT-16、D-TST-10、D-TST-11、[development-rules](../../development-rules.md) §2.2、01 の作業の計画（[FR-RHI-01](../01_画面クリアと三角形/FR-RHI-01.md)）から作った。

要件: 要件ごとに、Debug Layer のエラーと警告を 0 にする（L0）。

### 受け入れ条件（仕様書のまま）

1. L0 で D3D12 Debug Layer のエラーと警告が 0（FR-RHI-01 の条件と揃える）。
2. 消せない警告が出たら、抑制せず、その要件を保留にして理由を書く（[40_検証](../../仕様書/品質/40_検証.md) §3.1）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ・場所 | 名前 | 役割 |
|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface::Device` の Debug Layer の数え上げ | ある。使う。`ID3D12InfoQueue1::RegisterMessageCallback` でエラーと警告を数えてログに書く。`GetDebugMessageCount()` で数を返す。抑制しない |
| Runtime.exe | 終わるときの数の出力 | ある。使う（`RuntimeApp.cpp`、ヘッドレス実行は `HeadlessRun.cpp`）。終わるときに「Debug Layer: エラー N、警告 M」をログに書き、1 つでもあれば終了コード 1 |
| `Tests/Runtime.Tests/Common/` | GPU のテストの共通の確認 | GPU を使う doctest のテスト（値を測る L2 の判定を含む。D-TST-11）の終わりに、`GetDebugMessageCount() == 0` を確かめる |
| ヘッドレス実行（FR-TST-01） | L2 の Debug Layer と GPU-Based Validation | ある。使う。`RunTests.bat` の L2 の画像テスト（`:l2image`）は、`--debug-layer --gpu-validation`（D-EDT-16）を付けて回し、Runtime.exe と同じく数が 0 でなければ終了コードを 0 以外にする（決めたことの 1）。L2 の行を足すときは、同じ 2 つの引数を付ける |
| `Tests/RunTests.bat` | Runtime.exe の実行の行 | ある。使う。`RunTests.bat` の構成（Debug か Release）で `Runtime.exe --frames 3 --debug-layer` を実行する（D-ENG-51） |
| GPU を使う統合テスト | Runtime.exe の Debug Layer | 描いた結果を確かめる統合テストは、Runtime.exe を GPU と Debug Layer を有効にして起動する。GPU が使えない環境では理由を付けて SKIP。ほかの統合テストは `--null-render` のまま（D-TST-10） |

- InfoQueue のフィルタやメッセージの抑制は使わない（[development-rules](../../development-rules.md) §2.2）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. L0 で Debug Layer のエラーと警告が 0 | 要件ごとの動作検証では、関係するプロジェクトのビルドと、その要件の受け入れ条件のテストだけを Debug で回し、GPU を使う doctest と統合テストが数 0 で終わることを見る（D-PH-50）。Runtime.exe の実行と L2 のヘッドレス実行を含む全体は、まとまりの終わりの `RunTests.bat`（[build-and-test](../../rules/build-and-test.md) の表。D-PH-51）で、どれも数 0 で終わることを見る | `Build/test-results.txt` の該当の行、`Build/test-log.txt` の「Debug Layer: エラー 0、警告 0」の行 |
| 2. 消せない警告は抑制せず保留 | コードレビューで、差分に InfoQueue のフィルタや抑制が無いことを見る。保留にした要件は、まとまりのファイルの補足に「保留: 理由」がある | レビューの記録、まとまりのファイルの補足 |

### いつから、どう守り続けるか

- 始まり: 「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01。01）。
- 続け方: 要件ごとの完了の前には、関係するプロジェクトのビルドと受け入れ条件のテストだけを Debug で回す（D-PH-50）。`RunTests.bat` の全体は、まとまりの終わりに回す（[build-and-test](../../rules/build-and-test.md) の表。D-PH-51）。GPU を使うテストを足すたびに、共通の確認を通す。L2 の画像テストは「ヘッドレス実行と画像比較 CLI」（FR-TST-01。01 の最後）から加わる。GPU-Based Validation で遅くて回らないときは、測った時間を記録して利用者に聞く。
- エディタから起動したランタイムの Debug Layer の状態は、ステータスバーにも出る（「メニュー・ツールバー・ステータスバー」FR-EDT-05。03）。

### 先に要るもの

- 「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01。01）。
- L2 の分は「ヘッドレス実行と画像比較 CLI」（FR-TST-01。01）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. ヘッドレス実行に GPU-Based Validation を有効にする `--gpu-validation`（D-EDT-16）を足し、`RunTests.bat` の L2 の画像テストではいつも付ける。遅くて回らないときは、測った時間を記録して利用者に聞く。

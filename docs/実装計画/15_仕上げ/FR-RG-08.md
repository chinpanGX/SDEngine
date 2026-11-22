# FR-RG-08 Async Compute へのパス振り分け

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2）、D-RG-07、D-ENG-09、D-TST-09、U-03、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 14、[40_検証](../../仕様書/品質/40_検証.md) §3.5、規約から作った。

### 受け入れ条件（仕様書のまま）

確定: 画像テストが一致する。「PIX で前後を記録する」に替えて、

- (a) Async 版と、同じパスを全部グラフィックスのキューに置いた版の画像の差が、画像テストの行の範囲内。
- (b) Render Graph の出力で、対象のパス（SCGI、GTAO）のキューが Compute。

2 つのキューのパスの区間が重なることは、暫定の方法（案）で進める: `GetClockCalibration` で 2 つのキューの時計を突き合わせて判定し、突き合わせができなければこの条件を外して記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 14）。フレーム時間は、暫定値（案）同期版の 105% 以下で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/CommandQueue.h/.cpp` | `SDEngine::RenderHardwareInterface::CommandQueue`（`Direct` / `Compute`） | コンピュートのキューを足す。キューの間の待ち合わせ（フェンスの Signal / Wait）。`GetClockCalibration` とタイムスタンプの周波数を返す |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | — | コンピュートのコマンドリストとアロケータのプール（フレーム・イン・フライト。D-ENG-09） |
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp`（変える） | `PassQueue`（`Graphics` / `AsyncCompute`） | パスの登録にキューの指定を足す。コンパイルで、キューをまたぐ依存に待ち合わせを入れ、キューごとに記録して投入する。全部をグラフィックスに置く版も選べる（(a) の比較のため。選ぶ起動の引数は D-EDT-16 の一覧に無いので、[40_検証](../../仕様書/品質/40_検証.md) の FR-TST-01 の行に足してから使う） |
| RenderGraph | `RenderGraph/GpuTimer.h/.cpp`（「パスごとの PIX マーカーとタイムスタンプ」FR-RG-05 で作ったもの。変える） | — | コンピュートのキューのタイムスタンプを取り、2 つのキューの時計を突き合わせて、パスの区間を同じ時間軸に並べる |
| RenderPipeline | GTAO のパス（「GTAO と SSR」FR-RND-07）と SCGI のキャッシュの更新の 4 つのパス（Allocate、Schedule、Trace、Evict。FR-GI-03）（変える） | — | キューを `AsyncCompute` にして登録する。SCGI の Resolve 以降（FR-GI-04）はグラフィックスのキューに残す（決めたことの 2） |
| テスト | `Tests/Runtime.Tests/RenderGraph/AsyncComputeTests.cpp`、または `RunTests.bat` の L2 の行 | — | (a)、(b)、区間の重なり、フレーム時間の記録。GI の Async Compute 実行（FR-GI-07）も同じテストで判定する |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) Async 版と同期版の画像の差が範囲内 | `test_sponza`、1080p（決めたことの 1）を 2 つの版でヘッドレスで描き、2 枚を比べる（≤ 1/255、≤ 8/255）。Sponza が無いときは理由を付けて SKIP（D-TST-09） | `Build/test-results.txt` の行 |
| (b) SCGI と GTAO のキューが Compute | Render Graph の出力（FR-RG-06）で、GTAO と SCGI のキャッシュの更新の 4 つのパスのキューを確かめる | doctest の結果 |
| 区間の重なり（暫定の方法） | 1 フレームのタイムスタンプを読み戻し、突き合わせた時間軸で、コンピュートのパスとグラフィックスのパスの区間が重なる。突き合わせができなければ、この条件を外して記録する | doctest の結果と記録 |
| フレーム時間 ≤ 105%（暫定） | [40_検証](../../仕様書/品質/40_検証.md) §3.5 の測り方で 2 つの版を測り、比を記録する。基準機でないときは SKIP | 記録した値 |
| Debug Layer のエラーと警告が 0 | GPU-Based Validation を有効にして描く | `Build/test-log.txt` |

### 先に要るもの

- Render Graph のパス登録（FR-RG-01）〜Render Graph 情報のデバッガ連携（FR-RG-06）
- Enhanced Barriers への切替（FR-RG-07。表の並びで先）
- GTAO と SSR（FR-RND-07）、SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. (a) とフレーム時間は、`test_sponza`、1080p で測る。GTAO と SCGI の両方が動き、NFR-07 と同じ条件になる。
2. コンピュートのキューには、SCGI のキャッシュの更新の Allocate、Schedule、Trace、Evict の 4 つを置き、画面に出す Resolve 以降はグラフィックスのキューに残す。重い Trace を、ほかのパスと重ねるため。

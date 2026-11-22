# FR-RG-07 Enhanced Barriers への切替

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2）、D-RG-02、D-TST-09、U-03、[40_検証](../../仕様書/品質/40_検証.md) §3.5、§3.7、[cpp-runtime](../../rules/cpp-runtime.md)、規約から作った。

### 受け入れ条件（仕様書のまま）

確定: 画像テストが一致する。「PIX で前後を記録する」に替えて、

- (a) Enhanced Barriers 版と従来版を同じシーンで描き、画像の差が画像テストの行の範囲内（golden を使わない比較）。
- (b) GPU-Based Validation とバリアの警告が 0。
- (c) Render Graph の出力にバリアの方式と本数を残し、Enhanced 版の本数が従来版より多くない。

GPU フレーム時間の平均は、暫定値（案）従来版の 105% 以下で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。105% に根拠は無い）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/Barrier.h/.cpp` | `SDEngine::RenderHardwareInterface::BarrierMode`（`Legacy` / `Enhanced`）、`BarrierBatch` | バリアを方式に依らない形で受け、従来の `ResourceBarrier` か、Enhanced Barriers（`ID3D12GraphicsCommandList7::Barrier`）に変えて出す |
| RenderHardwareInterface | `RenderHardwareInterface/Device.h/.cpp`（足す） | `SupportsEnhancedBarriers()` | `CheckFeatureSupport` で Enhanced Barriers が使えるかを確かめ、起動ログに書く |
| RenderGraph | `RenderGraph/BarrierPlanner.h/.cpp`（「実行順とバリアの自動決定」FR-RG-02 で作ったもの。変える） | — | リソースの宣言から、Enhanced Barriers の Sync / Access / Layout を決める。方式と本数を Render Graph の出力（FR-RG-06）に足す |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | — | バリアの方式を起動の引数で選べるようにする（両方で描いて比べるため。既定は Enhanced）。引数は D-EDT-16 の一覧に無いので、[40_検証](../../仕様書/品質/40_検証.md) の FR-TST-01 の行に足してから使う |
| テスト | `Tests/Runtime.Tests/RenderGraph/EnhancedBarrierTests.cpp`、または `RunTests.bat` の L2 の行 | — | (a)〜(c) と GPU フレーム時間の記録 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) 2 つの版の画像の差が画像テストの行の範囲内 | `test_sponza`、1080p（決めたことの 1）を 2 つの方式でヘッドレスで描き、2 枚を比べる（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）。Sponza が無いときは理由を付けて SKIP（D-TST-09） | `Build/test-results.txt` の行 |
| (b) GPU-Based Validation とバリアの警告が 0 | GPU-Based Validation を有効にして描き、Debug Layer のメッセージの数が 0 | `Build/test-log.txt` |
| (c) Enhanced 版の本数が従来版以下 | Render Graph の出力の、方式と本数を比べる | doctest の結果と、出力の本数 |
| GPU フレーム時間 ≤ 105%（暫定） | [40_検証](../../仕様書/品質/40_検証.md) §3.5 の測り方（最初の 120 フレームを捨て、600 フレームの平均）で、`test_sponza`、1080p の 2 つの版を測り、比を記録する。基準機でないときは SKIP | 記録した値、`Build/test-results.txt` |

### 先に要るもの

- 実行順とバリアの自動決定（FR-RG-02）、Render Graph 情報のデバッガ連携（FR-RG-06。出力に方式と本数を足す）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）
- 比べるシーンで有効な描画の機能がそろっていること（13 Surface Cache GI まで）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. (a) と GPU フレーム時間は、`test_sponza`、1080p で測る。NFR-07 と同じ条件で、その時点の全機能が入る。

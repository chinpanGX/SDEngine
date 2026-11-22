# FR-RND-06 TAA とジッタ

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、D-RND-01、D-RND-07、D-RND-10、Q-ANIM-05、Q-TOON-04）、[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注（アウトラインのにじみ）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表、D-ENG-59、D-TST-12 から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: 画像テスト。
2. ジッタ列（Halton）が CPU の列と完全一致する。
3. 既知のオフセットでカメラを動かしたシーンで、履歴の再投影位置の誤差が 0.5 画素以下。
4. 静止カメラの時間安定性は、暫定値（案）「60 フレーム描き、画素ごとの標準偏差の平均 ≤ 1/255」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/TemporalAA/JitterSequence.h/.cpp` | `GetHaltonJitter(frame_index)` | Halton 列のジッタ（基数 2 と 3 の先頭 8 点を繰り返す）。射影行列にずらしを足す |
| RenderPipeline | `RenderPipeline/TemporalAA/TemporalHistory.h/.cpp` | `SDEngine::RenderPipeline::TemporalHistory` | 前のフレームの色（履歴）と、前のフレームのカメラの行列をカメラごとに持つ。解像度が変わったら作り直す |
| RenderPipeline | `RenderPipeline/TemporalAA/TemporalAntiAliasingPass.h/.cpp` | `AddTemporalAntiAliasingPass` | パス 14（TAA / Upscale）。Motion Vectors で履歴を再投影し、YCoCg の近傍クリップで混ぜる（D-RND-07）。D-PP-01 の順で Exposure の計測のあと、Depth of Field の前 |
| RenderPipeline（変更） | カメラの設定 | — | ジッタを掛けた射影行列と、掛けない行列の両方を持ち、モーションベクトルはジッタを除いて求める |
| Scene（変更） | `Scene/Components/Camera.h/.cpp` | `Camera` | URP と同じく Anti-aliasing（None / TAA。既定は TAA）を持つ。None のときは TAA のパスを足さず、ジッタも掛けない（仕様書 25_Inspector の Camera に先に足す） |
| シェーダ | `Runtime/Shaders/`: `TemporalAA/TemporalAA.hlsl`、`Common/ColorSpaceYCoCg.hlsli` | — | 再投影、近傍クリップ、混ぜ合わせ |
| Tests | `Tests/Runtime.Tests/RenderPipeline/JitterSequenceTests.cpp` | — | 受け入れ条件 2 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/TaaReprojectionTests.cpp` | — | 受け入れ条件 3、4（doctest の GPU のテスト。D-TST-11） |
| テストシーン | `Tests/Scenes/test_taa.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1、3、4。細い線と高いコントラストの縁を持つシーン。テストシーンの一覧（FR-TST-04）に足す。細かい中身は着手時に決める |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で `test_taa` を `--frames` で決まったフレーム数だけ描いて撮り、`--compare <候補>` で比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| 2. Halton が CPU の列と完全一致 | `JitterSequenceTests`: エンジンの列と、テストの中で計算した Halton 列を全要素で比べる | `Build/test-log.txt` の doctest の結果 |
| 3. 再投影位置の誤差 ≤ 0.5 画素 | `TaaReprojectionTests`: 目印のあるシーンでカメラを既知の量だけ動かし、再投影した位置を読み戻して、CPU で求めた位置と比べる | 同上 |
| 4. 時間安定性（暫定 ≤ 1/255） | 静止カメラで 60 フレーム描いて全部を読み戻し、画素ごとの標準偏差の平均を求めて記録する | `Build/test-log.txt` の測定値。[実装で確定すること](../../仕様書/実装で確定すること.md) への記録 |
| （16 の注）アウトラインのにじみ | アウトラインのパスは深度と MV を書く（D-RND-10。FR-TOON-04 で作ったもの）。TAA の有無（カメラの Anti-aliasing）で、`test_toon` のアウトラインの画素のコントラストを測って記録する（暫定。最後の人の確認で決める） | `Build/test-log.txt` の測定値 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: Anti-aliasing の既定は TAA なので、前のテストシーン（03、06〜09 のテストシーン）のカメラは Anti-aliasing を None にして保存し、候補画像を変えない | `Build/test-results.txt` の L2 の行（前のシーンが候補のまま PASS） |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01。Motion Vectors）、MToon のシェーディング（FR-TOON-02。トゥーンの MV）、トゥーンのアウトライン（FR-TOON-04。深度と MV を書く。D-RND-10）、アニメーション中のスキニング実行（FR-ANIM-03。前フレームの頂点。Q-ANIM-05）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。D-PP-01 の順）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- トゥーンのアウトラインのパスは、深度とモーションベクトルを書く（D-RND-10。12_描画 のパス表は書き換えてある）。
- Halton 列は基数 2 と 3 の先頭 8 点を繰り返す。
- 画像テストと再投影のテストのシーンは、細い線と高いコントラストの縁を持つ `test_taa` をテストシーンの一覧（FR-TST-04）に足し、受け入れ条件 1、3、4 で使う。中身は着手時に決め、40_検証 §3.8 に書く（仕様書の変更）。
- TAA の有効・無効は、URP と同じくカメラの Anti-aliasing（None / TAA）で選ぶ。既定は TAA。25_Inspector の Camera に先に足す（仕様書の変更）。

# FR-GI-06 スキニングメッシュの BLAS 更新

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2）、D-TOON-08、D-RND-01（パス 0）、D-TST-11、規約から作った。

### 受け入れ条件（仕様書のまま）

1. ポーズを変えたとき、BLAS の更新回数がちょうど 1 増え、ポーズが同じなら増えない（決定的な値）。
2. 01 の「ポーズを変えたあと、RT の影が新しいポーズに追従する」は、暫定値（案）「変えたポーズの CPU のメッシュに対するレイキャストの影のマスクと、RT の影のマスクの不一致が 1% 以下」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。スキニングの GPU と CPU の差の大きさは測らないと分からない）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/RaytracingScene.h/.cpp`（変える） | `RaytracingScene` のスキニングの BLAS | スキニング（パス 0。D-RND-01）が出した変形後の頂点バッファから BLAS を作る。パス 0 が実行されたフレーム（ポーズが変わったとき）だけ BLAS を更新し、更新の回数を数える。`GetBlasUpdateCount()` で読める。更新は refit（`PERFORM_UPDATE`）で行う（決めたことの 1） |
| RenderPipeline | `RenderPipeline/Passes/BlasUpdatePass.h/.cpp` | `SDEngine::RenderPipeline::BlasUpdatePass` | RenderGraph のパス。スキニングのパスの出力を読み、BLAS を refit する。ポーズが変わらないフレームは、パスを登録しない |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SkinnedBlasTests.cpp` | — | 受け入れ条件 1、2。`test_skinning_pose` のモデルを使う（値を測る L2 なので doctest の GPU のテスト。D-TST-11） |
| テスト | `Tests/Runtime.Tests/Common/ReferenceRaycaster.h/.cpp`（FR-GI-01 で作ったもの） | — | CPU でスキニングしたメッシュに対する影のマスク（受け入れ条件 2 の比較先） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ポーズを変えると更新回数が 1 増え、同じなら増えない | `SkinnedBlasTests`: 同じポーズで数フレーム描いて回数が変わらないこと、ポーズを 1 回変えて回数がちょうど 1 増えることを確かめる。refit も 1 回と数える | doctest の結果（`Build/test-log.txt`） |
| 2. CPU のメッシュの影との不一致 ≤ 1%（暫定） | 同じテストで、ポーズを変えたあとの RT の影のマスクを読み戻し、CPU でスキニングしたメッシュへのレイキャストの結果と比べ、不一致の割合を記録する。refit での Trace の時間も記録する | doctest の結果と、記録した値 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | `Build/test-log.txt` |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

### 先に要るもの

- DXR 基盤とレイクエリ影（FR-GI-01）
- スキニング（glTF の skin 変形）（FR-TOON-05）、アニメーション中のスキニング実行（FR-ANIM-03。ポーズが変わったときだけ実行する仕組み）
- Render Graph のパス登録（FR-RG-01）
- テストシーンの一覧（FR-TST-04。`test_skinning_pose`）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. BLAS の更新は refit（`PERFORM_UPDATE`）で始め、受け入れ条件 2 の値と Trace の時間を記録する。refit でも作り直しでも、更新回数は 1 と数える。

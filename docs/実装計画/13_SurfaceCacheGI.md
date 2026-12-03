# 13 Surface Cache GI

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 13 番目。前: [デモ v1](12_デモv1.md)、次: [デモ v2](14_デモv2.md) |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

DXR の基盤、パストレーサ、SCGI、Lighting ウィンドウ、GI のデバッグ表示。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| DXR 基盤とレイクエリ影 | FR-GI-01 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | [作業の計画](13_SurfaceCacheGI/FR-GI-01.md) 受け入れ条件 1・2 の doctest が PASS（不一致 0.00002 / 0.00125）。DeferredRenderer への登録は、読む側が無いため FR-GI-02 以降に回した。 | 検証済み |
| リファレンス・パストレーサ | FR-GI-02 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | [作業の計画](13_SurfaceCacheGI/FR-GI-02.md) 間接拡散の分散を下げる前は seed の差が 0.0333 で暫定許容値 0.01 を超えていた。直したあとは path tracer のテスト 4 件 PASS（furnace、一様な空、seed 差 0.00608）。4096 spp の候補画像は未検証（Codex の承認待ち）。 4096 spp の候補 2 枚の時間（Debug、640x360、1 フレーム 4 spp）は Cornell Box 全体 9.15 秒、Sponza 全体 37.26 秒で、1920x1080 のディスパッチ 1 回は約 0.27 秒。1 枚 5 分よりずっと短いので Tools/ には分けない。 受け入れ条件 4 つと NFR-02 は PASS（furnace ±2%、一様な空 ±1%、種違いの差 0.608%、Debug Layer 0）。Cornell Box と Sponza は未承認。NFR-03 と 4096 spp の時間は未検証。 | 検証済み |
| SCGI のキャッシュ本体 | FR-GI-03 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | D-GI-08 の v1。[作業の計画](13_SurfaceCacheGI/FR-GI-03.md) 法線の 8 方向を傾けた 3 本の軸の符号で分け（D-GI-14）、受け入れ条件 1・2・Debug Layer 0 は PASS（Cornell box の床の R/G 約 3.22）。NFR-11（Release のヒープ確保 0）と画像テストは未検証。 | 検証済み |
| SCGI の Resolve とライティング合成 | FR-GI-04 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | D-GI-08 の v2。[作業の計画](13_SurfaceCacheGI/FR-GI-04.md) 引き継ぎが 3 回を超えた。Quality プリセット、Resolve 系 4 パスとシェーダ、Deferred Lighting の合成、許容値までで、DeferredRenderer への配線、GBuffer からのサンプル経路、精度テスト（受け入れ条件 1・2・4）、画像の候補が残る。 引き継ぎが 3 回を超えた。条件 1・4 は FAIL（測定値 1.0000、間接拡散の出力が 0 と見られる。原因は未調査）、条件 2 は 0.0000（測り方に難あり）。画像の候補は未着手。 cbuffer の配置の食い違いを直し GI は出た。測定値は条件 1 が 0.83、条件 2 が 0.06、条件 4 が 0.83 で、暫定の許容値（D-TST-23）に届かない。原因は未調査。 Cornell の 3 枚の向きを直して誤差は 0.83 から 0.22 になったが、許容値（D-TST-23 の暫定値）に届かない。 まとまりの終わりの Debug 全体テスト（2026-12-01）で測った値: scgi_vs_path_tracer 0.2225（GI のみ 0.2162）、scgi_temporal_stability 0.0599。暫定の許容値（0.15、0.02）に届かず FAIL のまま、D-TST-25 によりマージする。 | 実装済み・未検証 |
| SCGI オーバーライドの項目 | FR-GI-05 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | [作業の計画](13_SurfaceCacheGI/FR-GI-05.md) 受け入れ条件のテストは Debug で PASS。毎フレームのヒープ確保 0 は Release で未検証。SurfaceCacheAccuracyTests の 2 件（0.2297 > 0.15、0.0612 > 0.02）は FR-GI-04 から落ちたままで、許容値は変えていない。 FR-GI-05 やり直し: 画面に出る（UI）は PASS（Editor.exe 不在は Directory.Build.props の直しで解消、Adding_surface_cache_GI_shows_its_nine_fields 合格）、(b) Inspector 9 項目は PASS（xUnit SurfaceCacheOverrideListsNineItemsAndDisablesPresetFieldsUnlessCustom 再実行で合格）、ブレンド・(a) reflection・補助の Custom は PASS（前の結果）、非機能 NFR-11 は 未検証（Release 未実行） | 実装済み・未検証 |
| スキニングメッシュの BLAS 更新 | FR-GI-06 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | [作業の計画](13_SurfaceCacheGI/FR-GI-06.md) 条件 1〜3 は Debug の doctest で PASS（不一致 0/65536）。画像テストと NFR-11 の Release は未検証。BlasUpdatePass は RaytracingScene が本番に未配線のため DeferredRenderer に未登録。 AC1 PASS（-tc=the skinned BLAS is updated exactly once per pose change）、AC2 PASS（不一致 0/65536、refit 0.013 ms）、Debug Layer 0 PASS、NFR-11 のヒープ確保 0 は未検証（Release 未実行）。ビルド RenderPipeline と Runtime.Tests は BUILD OK（Debug）。ファイルは変えていない。 Skipped: Release、画像テスト、GPU の 300 フレーム検証。Risk: AC2 の許容値 0.01 は暫定で、実測は 0 なので余裕が大きい。 AC1 PASS（-tc='the skinned BLAS is updated exactly once per pose change'、2160 assertions）、AC2 PASS（-tc='...within 1% of the CPU skinned mesh (provisional)'、mismatch 0/65536）、Debug Layer PASS（AC1 テストの GetDebugMessageCount()==0 が通過）、NFR-11 未検証（Release は回していない）、D-TST-12 画像 未承認（test_skinning_pose PASS、test_toon_* は 14 PASS と STALE 2（full_body、upper_body）。STALE は FAIL ではないが承認済みと不一致） | 実装済み・未検証 |
| GI デバッグパネル | FR-DBG-11 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](13_SurfaceCacheGI/FR-DBG-11.md) 画像 5 枚は Codex の承認待ち。Scene View のクリックから選ぶ画素への配線は Picked に座標が無く未接続（OnClicked の口まで）。 保留: Scene View のクリック座標を GI/selectedPixel へ届ける経路が docs に無い（Picked に座標が無い。D-EDT-16 と 29 §249 の食い違い）。利用者の判断待ち Picked の x,y（D-EDT-40）と GI パネルの Selected Pixel 書き込みを足した。画像テストと Release の確保 0 は未検証。 | 実装済み・未検証 |
| Realtime GI の状態パネル | FR-LGT-02 | [30_LightingとGameView](../仕様書/エディタ/30_LightingとGameView.md) | [作業の計画](13_SurfaceCacheGI/FR-LGT-02.md) 受け入れ条件のテストは PASS。SCGI 精度テストは許容値超え（0.2347 > 0.15）のまま（D-TST-23）。NFR-11 の Release 確認と目視確認は未検証。 保留: Realtime GI の Disabled 状態（D-DOC-122）の元になる、Renderer Feature ごとの有効の印が、Render Pipeline Asset のデータ（FR-INS-09）に無い。25_Inspector.md の図のチェックだけが根拠で、アセットの形を変えるかは利用者の判断待ち。 Renderer Feature の enabled（D-EDT-41）を足し、受け入れ条件のテストが Debug で合格した（Release の確保 0 は未検証）。 | 検証済み |
| Active Override の表示 | FR-LGT-03 | [30_LightingとGameView](../仕様書/エディタ/30_LightingとGameView.md) | [作業の計画](13_SurfaceCacheGI/FR-LGT-03.md) 証拠: ActiveOverrideViewModelTests、LightingWindowActiveOverrideTests、Runtime.Tests Volume panel 8 件が Debug で合格。 | 検証済み |

## 作業の単位（D-PH-56）

同じソースファイルを変える未着手の要件は、1 つの worktree の 1 つのブランチで、表の順に続けて作る。作業の単位は並列の worktree に分けない。要件ごとの流れ（実装、動作検証、レビュー）と状態の欄は、今までどおり要件ごとに進める。

- 単位 13-A（ブランチ `impl/13`）: FR-GI-01 → FR-GI-06。`AccelerationStructure`、`RaytracingScene`、`ReferenceRaycaster` を両方が変える。
- 単位 13-B: FR-GI-02 → FR-GI-03 → FR-GI-04 → FR-GI-05 → FR-DBG-11 → FR-LGT-02 → FR-LGT-03（表の順）。
  - `SurfaceCacheFeature` を FR-GI-03、FR-GI-04、FR-GI-05、FR-LGT-02 が、`SurfaceCacheGlobalIllumination`、`SchedulePass`、`TracePass` を FR-GI-03、FR-GI-05 が、`DeferredLightingPass` を FR-GI-04、FR-GI-05 が、`SurfaceCacheDebugPanel` を FR-DBG-11、FR-LGT-02 が、`LightingWindow` を FR-LGT-02、FR-LGT-03 が変える。
  - FR-GI-02 は、ほかと同じファイルを変えないが、FR-GI-03 の先に要るものなので、同じ単位に入れる。
- 13-B は FR-GI-01 が先に要る。並列にしないときは、表の順に `impl/13` で全部を作る。並列にするなら、FR-GI-01 のあとに、FR-GI-06 を `impl/13b` で作ってよい（13-A の残りは 13-B と同じファイルを変えない）。
- ほかのまとまりと共有するファイル（作業の単位を広げない）: `RaytracingScene` は 15 の FR-GI-07 も、`RaytracingSupport` は 15 の FR-GI-07-SER も、`CommandList` は 09 の FR-PP-01 と 15 の FR-RG-08、FR-GI-07-SER も、`ImageCompare` は 15 の FR-RND-08 も、`DeferredLightingPass` は 10 の FR-RND-07 と 15 の FR-RND-09 も、`LightingWindow` は 08 の FR-LGT-01 も、`RenderExtractSystem.cpp` は 08 と 09 の要件も変える。15 の要件は 13 の GI を先に要るので、13 に入れない。まとまりの番号の順に作る。

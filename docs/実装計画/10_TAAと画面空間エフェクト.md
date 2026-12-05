# 10 TAA と画面空間エフェクト

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 10 番目。前: [ポストプロセス](09_ポストプロセス.md)、次: [再生中の操作](11_再生中の操作.md) |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

TAA、被写界深度とモーションブラー、GTAO と SSR、Unity / URP と同じパラメータ名と実行順の確認。レンズフレア（FR-PP-06）と AgX / HDR 出力（FR-PP-07）は、同じファイルを変える要件と続けて作るため、2026-11-25 に 09 へ移した（D-PH-56）。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| TAA とジッタ | FR-RND-06 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](10_TAAと画面空間エフェクト/FR-RND-06.md) 引き継ぎが 3 回を超えた。TAA のパスとシェーダまで。履歴の持ち主の配線、受け入れ条件のテスト、--camera-motion、test_taa.scene が未着手。 引き継ぎが 3 回を超えた。履歴の持ち主までで、TaaReprojectionTests、tolerances.json、--camera-motion、test_taa.scene が残る 静止カメラの安定度は 1.9918/255 で暫定値 1/255 を超え、測り方は利用者の判断待ち。URP 17.7.0 との突き合わせは未検証。 静止カメラの安定度は許容値を 2.55/255（0.01。D-TST-28）にして PASS（1.9918/255、2026-12-04）。 AC1 PASS（Test-Images taa 5 件 PASS、test_taa mean 0 max 0）、AC2 PASS（-tc=the jitter sequence*、ApplyJitter*）、AC3 PASS（history reprojection*、誤差 0.0017〜0.0018 px ≤ 0.5）、AC4 PASS（static camera*、1.9918/255 ≤ 2.55/255）、アウトラインのにじみ PASS（記録のみ: none 0.7387、taa 0.3798）、D-TST-12 未検証（まとまりの終わりの画像テストで確認）、規約（Debug Layer 0、ヒープ確保 0）未検証（RunTests.bat のみで確かめる項目。画像テストの Debug Layer 判定は通過）。ファイルは変更していない。 | 実装済み・未検証 |
| 露出ヒストグラムと TAA 確認表示 | FR-DBG-10 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | モーションベクトルと TAA の表示があるので、TAA（FR-RND-06）のあとに置く。[作業の計画](10_TAAと画面空間エフェクト/FR-DBG-10.md) 画像テスト 4 件は Codex の承認待ち。単体テストは PASS。 AC1 PASS（画像 4 件 PASS、ただし manifest は approved=false の未承認。候補との差 0）、関連のパネル組み立て PASS（doctest 3 件、xUnit 1 件）、選ばないときのパス非挿入と MV の色 PASS（doctest 4 件を含む計 7 件）、規約の Debug Layer 0 と NFR-11 は未検証（全体の RunTests を回していない）。ビルドは sd.ps1 build -Project Runtime.Tests が BUILD OK（C++ の警告の確認は未実施）。 | 実装済み・未検証 |
| GTAO と SSR | FR-RND-07 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](10_TAAと画面空間エフェクト/FR-RND-07.md) 引き継ぎが 3 回を超えた。GTAO・SSR・トゥーンの受け取りは組み込み済み。残りは Build/handoff/FR-RND-07.md（ToonScreenSpaceTests、SSR と GTAO の読み戻しテスト、AA None の履歴コピー、DebugView の AO、test_gtao_ssr.scene）。 画像テストの場面 test_gtao_ssr.scene は未作成（TestScenes.cpp と manifest の登録が要る）。ToonScreenSpace など doctest は PASS。 FR-RND-07 動作検証（worktree C:\Work\SDEngine-impl4）: AC1 PASS（test_gtao_ssr、差 0、ただし manifest は approved=false で golden は未承認）、AC2 PASS（ToonScreenSpace 2 件）、関連 PASS（ScreenSpacePassSkip 5 件）、HZB PASS（DepthPyramid 1 件）、D-TST-12 未検証（前シーンの L2 は全体の RunTests を回していない）、規約（Debug Layer 0、NFR-11）未検証（全体の RunTests を回していない）。ビルド Runtime.Tests は BUILD OK（C++ の警告の確認は未実施）。注: worktree の現在のブランチは impl/13 で、FR-RND-07 のコミットは同じブランチにある。 | 実装済み・未検証 |
| 被写界深度とモーションブラー | FR-PP-05 | [14_ポストプロセス](../仕様書/描画/14_ポストプロセス.md) | [作業の計画](10_TAAと画面空間エフェクト/FR-PP-05.md) 単体テスト（パスの省略、パニーニの位置）は PASS。画像テストは未検証で、Codex の承認待ち。test_pp_motion_blur_objects の白いすじは既存のスキンメッシュの崩れ（test_animation_pose でも出る） FR-PP-05: AC1 画像テスト PASS（5 枚、承認済み、FAIL 0）、パスの省略 PASS（-tc="*motion blur and panini are skipped when inactive*"、27 assertions）、Panini の位置は記録のみ（0.000〜0.037 px、PASS）。前シーンの候補（D-TST-12）、FR-PP-08 の実行順、全体の Debug Layer 0 と NFR-11 は未検証。ファイルは変えていない。 | 実装済み・未検証 |
| Unity / URP と同じパラメータ名と実行順 | FR-PP-08 | [14_ポストプロセス](../仕様書/描画/14_ポストプロセス.md) | 18 種の効果がそろってから判定するので、最後の効果の FR-PP-05 のあとに置く（D-PH-14。FR-PP-06 と FR-PP-07 は 09 にある）。[作業の計画](10_TAAと画面空間エフェクト/FR-PP-08.md) 受け入れ条件のテスト UrpReference* は 4/4 PASS（Debug）。urp_reference.json の確認は最後の人の確認で行う。 FR-PP-08: AC1 PASS（-tc='*UrpReference*'、4/4、assertions 210/210）、AC2 PASS（URL の doctest）、AC3 未検証（最後の人の確認の項目で、テストでは判定できない）。Runtime.Tests の Debug ビルドは BUILD OK。ファイルは変えていない。 | 実装済み・未検証 |

## 作業の単位（D-PH-56）

同じソースファイルを変える未着手の要件は、1 つの worktree の 1 つのブランチで、表の順に続けて作る。作業の単位は並列の worktree に分けない。要件ごとの流れと状態の欄は、今までどおり要件ごとに進める。

- 単位 10-A（ブランチ `impl/10`）: FR-RND-06 → FR-DBG-10。`TemporalAA.hlsl` と `TemporalAntiAliasingPass.cpp` を両方が変える。
- 単位 10-B: FR-PP-05 → FR-PP-08。`PostProcessPass.cpp` を両方が変える。FR-PP-05 は FR-RND-06 が先に要るので、10-A の FR-RND-06 を取り込んでから作る。
- 単位 10-C: FR-RND-07（GTAO と SSR）。表のほかの要件と同じソースファイルを変えない。FR-RND-06 を取り込んでから作る。
- 10-B と 10-C は、10-A の FR-RND-06 のあとなら、`impl/10b` などに分けて並列に作ってよい（docs/development-rules.md §5）。並列にしないときは表の順に `impl/10` で作る。
- 後ろのまとまりと共有するファイル（作業の単位を広げない）: `GtaoPass` は 15 の FR-RG-08 も、`RenderPipelineAsset.cpp` は 15 の FR-RND-08、FR-RND-09 も、`DeferredLightingPass` は 13 の FR-GI-04、FR-GI-05 と 15 の FR-RND-09 も、`AntiAliasingMode.h` と `Camera.h` は 15 の FR-RND-10 も変える。後ろの要件は GI やレンダーグラフの要件を先に要るので、10 に入れない。10 を `main` にマージしてから、まとまりの番号の順に作る。
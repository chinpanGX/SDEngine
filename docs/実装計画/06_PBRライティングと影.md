# 06 PBR ライティングと影

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 6 番目。前: [Runtime の起動処理の分割](05_Runtimeの起動処理の分割.md)、次: [セルルック、スキニング、アニメーション](07_セルルック・スキニング・アニメーション.md) |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

GBuffer、Lit、クラスタードライト、影。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| Deferred 描画の骨格 | FR-RND-01 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-01.md) furnace 6 球は差 0 で PASS。test_primitives、test_overlay、test_volume_gizmo の未承認候補の作り直しと、承認済み test_sponza の扱いの判断が未了。 ホワイトファーネスは IBL スタブと DFG LUT 無しのため FAIL（球 3 が 0.548、球 4 が 0.276、ほかは 0.02 以内）。FR-RND-05 のあとで判定する。 | 実装済み・未検証 |
| 固定露出と暫定トーンマップ | FR-RND-02 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-02.md) test_furnace の候補画像の作り直しと 40_検証 §3.9 への記録が未了（人の判断待ち）。ほかの検証は PASS。 | 実装済み・未検証 |
| クラスタードライトと透明パス | FR-RND-03 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-03.md) L0、L1、UI は PASS。L2 の前のシーン 5 つの compare は HEAD 4718d9d から既に FAIL（今回の変更で変わっていない）。 | 実装済み・未検証 |
| 影（CSM・シャドウアトラス） | FR-RND-04 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-04.md) test_shadows の候補は未承認、--count-allocations は未検証。ほかの 5 シーンの画像不一致は impl/06 の 105b5fe に既にある。 | 実装済み・未検証 |
| 描画モード切替とデバッグ表示 | FR-SV-08 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | [作業の計画](06_PBRライティングと影/FR-SV-08.md) FR-SV-08 の受け入れ条件は Debug で PASS（test_debug_view_* の画像 5 件、DebugViewTests、xUnit）。L2 の test_furnace など 5 件は FR-RND-02 以前の基準画像のため FAIL | 検証済み |
| Material（Lit）の Inspector | FR-INS-08 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](06_PBRライティングと影/FR-INS-08.md) RESULT: FAIL（既知の画像 3 件 test_overlay、test_primitives、test_volume_gizmo のみ。test_sponza は SKIP。FR-RND-01 の Deferred 化で人の判断待ち）。LitMaterialInspector の UI テスト 2 件 PASS、xUnit 1232 件 PASS。DocSet/DocPatch の Runtime への送信と Mesh Renderer の Materials 欄からの入口は未実装 | 検証済み |
| アセットの新規作成 | FR-PRJ-04 | [26_Project](../仕様書/エディタ/26_Project.md) | Material の作成と編集を確かめるため、Material（Lit）の Inspector（FR-INS-08）のあとに置く。[作業の計画](06_PBRライティングと影/FR-PRJ-04.md) 動作検証: CreateAsset の xUnit 14 件と UI 自動化 1 件が PASS（画像テストの既知 3 件のみ FAIL）。 CreateAsset の xUnit と統合テストが PASS（xUnit 1247 件 failed 0）。L2 画像の 3 件 FAIL は承認待ちの候補画像で無関係。 | 検証済み |
| Render Pipeline Asset の Inspector | FR-INS-09 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](06_PBRライティングと影/FR-INS-09.md) D-EDT-36 の形にそろえて再検証: RenderPipelineAssetInspectorUiTests と RenderPipelineAsset の doctest 9 件と Editor.Tests 254 件が PASS。 | 検証済み |
| Material / Lighting のデバッグ表示 | FR-DBG-07 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](06_PBRライティングと影/FR-DBG-07.md) L1 と GPU のテストは PASS。画像テストは未承認で未検証。L2-i の DebugViewSharingTests は、b7ac2ad の時点からある Runtime 起動直後の落ち（PlacementIntegrationTests も同じ）で通らない。 受け入れ条件の doctest 31 件（Material と Lighting のパネルの共有、debug view の値）、DebugViewSharingTests、PlacementIntegrationTests、TolerancesHashTests が Debug で PASS した。 | 検証済み |
| PIX キャプチャボタン | FR-DBG-08 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](06_PBRライティングと影/FR-DBG-08.md) RunTests.bat Debug の RESULT: PASS（PIX の .wpix が 10 秒以内にできた）。--pix-capture は 2 フレーム目を撮る。 | 検証済み |

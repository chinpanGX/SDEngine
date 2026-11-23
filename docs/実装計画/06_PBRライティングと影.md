# 06 PBR ライティングと影

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 6 番目。前: [Runtime の起動処理の分割](05_Runtimeの起動処理の分割.md)、次: [セルルック、スキニング、アニメーション](07_セルルック・スキニング・アニメーション.md) |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

GBuffer、Lit、クラスタードライト、影。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| Deferred 描画の骨格 | FR-RND-01 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-01.md) furnace 6 球は差 0 で PASS。test_primitives、test_overlay、test_volume_gizmo の未承認候補の作り直しと、承認済み test_sponza の扱いの判断が未了。 | 実装済み・未検証 |
| 固定露出と暫定トーンマップ | FR-RND-02 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-02.md) test_furnace の候補画像の作り直しと 40_検証 §3.9 への記録が未了（人の判断待ち）。ほかの検証は PASS。 | 実装済み・未検証 |
| クラスタードライトと透明パス | FR-RND-03 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-03.md) L0、L1、UI は PASS。L2 の前のシーン 5 つの compare は HEAD 4718d9d から既に FAIL（今回の変更で変わっていない）。 | 実装済み・未検証 |
| 影（CSM・シャドウアトラス） | FR-RND-04 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-04.md) test_shadows の候補は未承認、--count-allocations は未検証。ほかの 5 シーンの画像不一致は impl/06 の 105b5fe に既にある。 | 実装済み・未検証 |
| 描画モード切替とデバッグ表示 | FR-SV-08 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | [作業の計画](06_PBRライティングと影/FR-SV-08.md) | 未着手 |
| Material（Lit）の Inspector | FR-INS-08 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](06_PBRライティングと影/FR-INS-08.md) | 未着手 |
| アセットの新規作成 | FR-PRJ-04 | [26_Project](../仕様書/エディタ/26_Project.md) | Material の作成と編集を確かめるため、Material（Lit）の Inspector（FR-INS-08）のあとに置く。[作業の計画](06_PBRライティングと影/FR-PRJ-04.md) | 未着手 |
| Render Pipeline Asset の Inspector | FR-INS-09 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](06_PBRライティングと影/FR-INS-09.md) 受け入れ条件の UI テスト 1 件 PASS、C++ 8 件と C# 11 件も PASS。 | 検証済み |
| Material / Lighting のデバッグ表示 | FR-DBG-07 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](06_PBRライティングと影/FR-DBG-07.md) | 未着手 |
| PIX キャプチャボタン | FR-DBG-08 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](06_PBRライティングと影/FR-DBG-08.md) RunTests.bat Debug の RESULT: PASS（PIX の .wpix が 10 秒以内にできた）。--pix-capture は 2 フレーム目を撮る。 | 検証済み |

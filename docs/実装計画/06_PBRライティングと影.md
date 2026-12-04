# 06 PBR ライティングと影

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 6 番目。前: [Runtime の起動処理の分割](05_Runtimeの起動処理の分割.md)、次: [セルルック、スキニング、アニメーション](07_セルルック・スキニング・アニメーション.md) |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

GBuffer、Lit、クラスタードライト、影。 基準画像5枚の更新は [検証の変更履歴](../仕様書/品質/40_検証.md) §3.9 に記録済み。`test_primitives`、`test_overlay`、`test_volume_gizmo` は承認済み。`test_sponza` と `test_furnace` は FR-RND-05 の実装後に候補を作り直す（D-TST-21）。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| Deferred 描画の骨格 | FR-RND-01 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-01.md) ホワイトファーネスは IBL スタブと DFG LUT 無しのため FAIL（球 3 の差 0.548、球 4 の差 0.276、許容差 0.02）。FR-RND-05 のあとで再判定する。 受け入れ条件のテストは FAIL 0。test_furnace は未承認で STALE。NFR-11 と NFR-03 は未検証。 | 検証済み |
| 固定露出と暫定トーンマップ | FR-RND-02 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-02.md) `test_furnace` の候補は更新・記録済み。承認は D-TST-21 に従う。ほかの検証は PASS。 AC1 PASS（-tc='PBR Neutral*'、max error 3.04e-05）、AC2 PASS（-tc='exposure from EV100*'、max rel err 2.54e-07）、Debug Layer の警告・エラーなし（3 テストの出力のみ）、補助の Inspector（UI 自動化）と画像の候補作り直しは未検証。ビルドは sd.ps1 build -Project Runtime.Tests で BUILD OK（ログの警告行は確かめていない）。未確認: 全体の test-log.txt、UI 自動化、画像テスト。 UI 自動化 BasicComponents は Editor.exe を作り直して 6/6 PASS。 | 検証済み |
| クラスタードライトと透明パス | FR-RND-03 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-03.md) L0、L1、UI は PASS。L2 の前のシーン 5 つの compare は HEAD 4718d9d から既に FAIL（今回の変更で変わっていない）。 FR-RND-03 の条件ごとの結果: L0 ビルド PASS（BUILD OK）、受け入れ条件 1（test_clustered_lights の画像テスト）PASS（mean 0、max 0）、（補助）クラスタの割り当て PASS（GPU のリストが CPU 参照と一致、捨てた数 0）、（補助）分割、減衰、並べ方 PASS（ClusterGridTests 11 件を含む -tc の 12 件すべて passed）、（D-TST-12）前のシーンの候補 未承認（PASS 3 件、STALE 4 件: test_shadows、test_shadows_cascades、test_primitives、test_furnace。全シーンは未実行）、Debug Layer 0 PASS、ヒープ確保 0 未検証（--count-allocations 未実行）。ファイルは変更していない。 | 実装済み・未検証 |
| 影（CSM・シャドウアトラス） | FR-RND-04 | [12_描画](../仕様書/描画/12_描画.md) | [作業の計画](06_PBRライティングと影/FR-RND-04.md) test_shadows の候補は未承認、--count-allocations は未検証。ほかの 5 シーンの画像不一致は impl/06 の 105b5fe に既にある。 AC1 PASS（test_shadows と test_shadows_cascades の画像、候補との一致。approved は false、候補は worktree で未コミット）、補助 PASS（CascadeSplit、ShadowAtlas、ShadowSettings の doctest 8 件すべて passed）、D-TST-12 未検証（受け入れ条件外の画像は全体の区切りで）、ヒープ確保 0 未検証（Release のみ、規則で未実行） | 実装済み・未検証 |
| 描画モード切替とデバッグ表示 | FR-SV-08 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | [作業の計画](06_PBRライティングと影/FR-SV-08.md) FR-SV-08 の受け入れ条件は Debug で PASS（test_debug_view_* の画像 5 件、DebugViewTests、xUnit）。L2 の test_furnace など 5 件は FR-RND-02 以前の基準画像のため FAIL | 検証済み |
| Material（Lit）の Inspector | FR-INS-08 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](06_PBRライティングと影/FR-INS-08.md) `8875efc` で Material 編集の DocPatch / DocSet 送信と Mesh Renderer の Materials 欄から開く操作を実装。`ccc26c8` で Runtime の同期テスト 15 件、Editor の Material・同期テスト 95 件、Open ボタンの UI テストが PASS。 | 検証済み |
| アセットの新規作成 | FR-PRJ-04 | [26_Project](../仕様書/エディタ/26_Project.md) | Material の作成と編集を確かめるため、Material（Lit）の Inspector（FR-INS-08）のあとに置く。[作業の計画](06_PBRライティングと影/FR-PRJ-04.md) CreateAsset の xUnit、統合テスト、UI 自動化が PASS。 | 検証済み |
| Render Pipeline Asset の Inspector | FR-INS-09 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](06_PBRライティングと影/FR-INS-09.md) D-EDT-36 の形にそろえて再検証: RenderPipelineAssetInspectorUiTests と RenderPipelineAsset の doctest 9 件と Editor.Tests 254 件が PASS。 D-PH-63: Default Profile が renderer の Volume のブレンドに届く（DeferredDefaultProfileTests ほか Debug PASS）。 | 検証済み |
| Material / Lighting のデバッグ表示 | FR-DBG-07 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](06_PBRライティングと影/FR-DBG-07.md) L1 と GPU のテストは PASS。画像テストは未承認で未検証。L2-i の DebugViewSharingTests は、b7ac2ad の時点からある Runtime 起動直後の落ち（PlacementIntegrationTests も同じ）で通らない。 受け入れ条件の doctest 31 件（Material と Lighting のパネルの共有、debug view の値）、DebugViewSharingTests、PlacementIntegrationTests、TolerancesHashTests が Debug で PASS した。 | 検証済み |
| PIX キャプチャボタン | FR-DBG-08 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](06_PBRライティングと影/FR-DBG-08.md) RunTests.bat Debug の RESULT: PASS（PIX の .wpix が 10 秒以内にできた）。--pix-capture は 2 フレーム目を撮る。 | 検証済み |

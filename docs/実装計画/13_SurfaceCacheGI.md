# 13 Surface Cache GI

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 13 番目。前: [デモ v1](12_デモv1.md)、次: [デモ v2](14_デモv2.md) |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

DXR の基盤、パストレーサ、SCGI、Lighting ウィンドウ、GI のデバッグ表示。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| DXR 基盤とレイクエリ影 | FR-GI-01 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | [作業の計画](13_SurfaceCacheGI/FR-GI-01.md) | 未着手 |
| リファレンス・パストレーサ | FR-GI-02 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | [作業の計画](13_SurfaceCacheGI/FR-GI-02.md) | 未着手 |
| SCGI のキャッシュ本体 | FR-GI-03 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | D-GI-08 の v1。[作業の計画](13_SurfaceCacheGI/FR-GI-03.md) | 未着手 |
| SCGI の Resolve とライティング合成 | FR-GI-04 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | D-GI-08 の v2。[作業の計画](13_SurfaceCacheGI/FR-GI-04.md) | 未着手 |
| SCGI オーバーライドの項目 | FR-GI-05 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | [作業の計画](13_SurfaceCacheGI/FR-GI-05.md) | 未着手 |
| スキニングメッシュの BLAS 更新 | FR-GI-06 | [15_SurfaceCacheGI](../仕様書/描画/15_SurfaceCacheGI.md) | [作業の計画](13_SurfaceCacheGI/FR-GI-06.md) | 未着手 |
| GI デバッグパネル | FR-DBG-11 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](13_SurfaceCacheGI/FR-DBG-11.md) | 未着手 |
| Realtime GI の状態パネル | FR-LGT-02 | [30_LightingとGameView](../仕様書/エディタ/30_LightingとGameView.md) | [作業の計画](13_SurfaceCacheGI/FR-LGT-02.md) | 未着手 |
| Active Override の表示 | FR-LGT-03 | [30_LightingとGameView](../仕様書/エディタ/30_LightingとGameView.md) | [作業の計画](13_SurfaceCacheGI/FR-LGT-03.md) | 未着手 |
| DXR 非対応 GPU 向けフォールバック | FR-GI-08 | [描画](../仕様書/任意/描画.md) | 任意（ストレッチ）。[作業の計画](13_SurfaceCacheGI/FR-GI-08.md) | 未着手 |

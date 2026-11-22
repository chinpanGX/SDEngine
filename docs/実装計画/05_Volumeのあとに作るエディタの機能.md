# 05 Volume のあとに作るエディタの機能

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 5 番目。前: [Volume のコアと Inspector](04_VolumeのコアとInspector.md)、次: [PBR ライティングと影](06_PBRライティングと影.md) |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

Volume を扱う部分を含むので、Volume のコアと Inspector のあとに作る（未確認事項 U-02）。利用者が 2026-11-20 に、範囲を狭めず、要件を丸ごとここに置くと決めた（D-PH-08）。Project のドラッグ＆ドロップ（FR-PRJ-02）、アセット参照フィールドの割り当て（FR-INS-07）、シーンの保存と読み込み（FR-EDT-09）、配置（FR-PLC-01〜03）は、これらに依存するので、ここに置く。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| ECS から RenderGraph への描画データ受け渡し | FR-ECS-04 | [20_ECS](../仕様書/基盤/20_ECS.md) | [作業の計画](05_Volumeのあとに作るエディタの機能/FR-ECS-04.md) | 未着手 |
| ビューポート内オーバーレイ表示 | FR-SV-02 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | [作業の計画](05_Volumeのあとに作るエディタの機能/FR-SV-02.md) | 未着手 |
| Hierarchy の作成メニュー | FR-HIE-03 | [24_Hierarchy](../仕様書/エディタ/24_Hierarchy.md) | [作業の計画](05_Volumeのあとに作るエディタの機能/FR-HIE-03.md) | 未着手 |
| ファイル監視とホットリロード | FR-PRJ-03 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](05_Volumeのあとに作るエディタの機能/FR-PRJ-03.md) | 未着手 |
| アセットの新規作成 | FR-PRJ-04 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](05_Volumeのあとに作るエディタの機能/FR-PRJ-04.md) | 未着手 |
| GUID と .meta | FR-PRJ-05 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](05_Volumeのあとに作るエディタの機能/FR-PRJ-05.md) | 未着手 |
| Project のドラッグ＆ドロップ | FR-PRJ-02 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](05_Volumeのあとに作るエディタの機能/FR-PRJ-02.md) | 未着手 |
| アセット参照フィールドの割り当て | FR-INS-07 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](05_Volumeのあとに作るエディタの機能/FR-INS-07.md) | 未着手 |
| シーンの保存と読み込み | FR-EDT-09 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | GUID と .meta（FR-PRJ-05）と、描画データの取り出し（FR-ECS-04）のあと。[作業の計画](05_Volumeのあとに作るエディタの機能/FR-EDT-09.md) | 未着手 |
| 作成物の注視点への配置 | FR-PLC-01 | [28_配置](../仕様書/エディタ/28_配置.md) | 作成メニュー（FR-HIE-03）のあと。[作業の計画](05_Volumeのあとに作るエディタの機能/FR-PLC-01.md) | 未着手 |
| モデルのドラッグ配置 | FR-PLC-02 | [28_配置](../仕様書/エディタ/28_配置.md) | GUID と .meta（FR-PRJ-05）のあと。[作業の計画](05_Volumeのあとに作るエディタの機能/FR-PLC-02.md) | 未着手 |
| 内蔵プリミティブ | FR-PLC-03 | [28_配置](../仕様書/エディタ/28_配置.md) | 描画データの取り出し（FR-ECS-04）のあと。[作業の計画](05_Volumeのあとに作るエディタの機能/FR-PLC-03.md) | 未着手 |

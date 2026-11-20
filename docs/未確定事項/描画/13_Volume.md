# 13 Volume: 未確定事項

| 項目 | 内容 |
|---|---|
| 対象 | [仕様書/13_Volume.md](../../仕様書/描画/13_Volume.md) |
| 作成日 | 2026-11-20 |
| 注意 | 「案」は下書き（[B_acceptance_criteria.md](../../notes/B_acceptance_criteria.md)）の提案で、決定ではない。実装していない。DX12_Engine_Plan.md §6.2 のコードは「設計スケッチ（擬似コード）」で、決定ではない |

## 1. 未確定の項目

### X-13-01 `Volume` のフィールドと LayerMask
- 論点: 04 Q-PLC-04（推奨案の採用）は「Layer は Volume の LayerMask に使う」とする。しかし D-VOL-05 の `Volume` のフィールドは Mode、Blend Distance、Weight、Priority、Profile だけで、LayerMask も、有効 / 無効の切替も無い。D-VOL-03 のブレンドのコードは `!enabled` を条件に使うが、`enabled` が D-VOL-05 のフィールドかは書かれていない。
- 選択肢: (a) `Volume` に有効 / 無効と LayerMask（Volume 側、またはカメラ側のマスク）を足す。(b) LayerMask は使わない（Q-PLC-04 を直す）。
- 推奨: なし。
- なぜ未確定: 決定どうしが読み合わない。DX12_Engine_Plan.md §6.2 の `VolumeManager::Update(stack, triggerPos, LayerMask mask)` は、マスクがカメラ側から渡る形に見えるが、これは設計スケッチで、決定ではない。
- 決まったら: 仕様書 §3.1 の D-VOL-05 の周りと FR-VOL-01。Layer の一覧は [25_Inspector.md](../../仕様書/エディタ/25_Inspector.md)（FR-INS-01）に関わる。

### X-13-02 ブレンドの距離の基準点と、同じ priority の順序
- 論点: D-VOL-03 の「形状までの最短距離」を、どの点から測るかが書かれていない（カメラの位置か、別の「トリガー」の位置か）。FR-DBG-06 は「カメラを選ぶと、影響している Volume を出す」とあり、Stack がカメラごとであることを示唆するが、決定の本文には無い。また「priority の昇順に並べる」で、priority が同じ Volume の順序が決まっていない。
- 選択肢: 基準点: (a) カメラの位置 (b) 別に指定できるトリガー。同順位: (a) 登録順 (b) 階層の順 (c) その他。
- 推奨: なし。
- なぜ未確定: 決定に無い。FR-VOL-01 の受け入れ条件（priority、weight、blendDistance の CPU テスト）の期待値を作るには、決める必要がある。
- 決まったら: 仕様書 §3.1 のブレンドのコードの注記。

### X-13-03 Default Profile の置き場所と既定の内容
- 論点: D-VOL-06 は Default Profile を「持つ」とだけ書く。どこで指定するか（Project Settings は作らない。D-SCOPE-13。Render Pipeline Asset の Inspector（FR-INS-09）が受け皿かもしれないが、決定ではない）と、既定の中身（空か、何かが入っているか）が決まっていない。
- 選択肢: (a) Render Pipeline Asset に持たせる。(b) 別の場所。内容: (a) 空 (b) 既定の効果を入れる。
- 推奨: なし（(a) は私の推測で、根拠は無い）。
- なぜ未確定: 決定に無い。
- 決まったら: 仕様書 §3.1 の D-VOL-06、[25_Inspector.md](../../仕様書/エディタ/25_Inspector.md) の FR-INS-09。

### X-13-04 FR-VOL-03 の「Add Override に出て」の判定手段と、ダミー 2 種の中身
- 論点: 受け入れ条件の「Add Override に出て」は UI の表示。判定手段が書かれていない。ダミー 2 種のパラメータ（どの型を使うか）も書かれていない。
- 選択肢（案 B）: ViewModel テストで、Add Override の候補一覧にダミー 2 種が含まれる。追加 → 値の編集 → 保存 → 読み込みの往復で、値が完全一致。ダミーには、D-VOL-02 の型を網羅させる（これは私の案で、B には無い）。
- 推奨: 案 B。
- なぜ未確定: UI 自動化を導入するという決定はある（U-03-6）が、使う道具と対象の範囲は未決。ViewModel テストの扱い（D-TST-06）も、見直しの対象に入っている。
- 決まったら: 仕様書 §2 の FR-VOL-03。

### X-13-05 Profile の JSON の細目
- 論点: D-VOL-07 の JSON は「例」。次が決まっていない: (1) ファイルの拡張子（DX12_Engine_Plan.md §6.2 の擬似コードのコメントに `.volumeprofile` とあるが、決定ではない）。(2) `guid` の置き場所。D-ENG-10 は GUID を `.meta`（サイドカー）に持つとし、例の JSON は本体に `guid` を持つ。(3) enum の表記（例は `"ACES2"`。D-PP-03 のモードの名前は「ACES 2.0」）。(4) Color の形式（例は `[0, 0, 0, 1]`。リニアかどうか）。(5) Curve の保存形式。
- 選択肢: なし（案を作っていない）。
- 推奨: なし。
- なぜ未確定: 決定に無い。FR-VOL-02 の往復テストには影響しないが、Profile の互換性（schemaVersion。U-11 の決定 3 は「シーン JSON に schemaVersion」）に関わる。
- 決まったら: 仕様書 §3.1 の D-VOL-07 の下の注記。[26_Project.md](../../仕様書/エディタ/26_Project.md)（FR-PRJ-05）。

## 2. 食い違い

| # | 食い違い | 出典 A | 出典 B | この仕様書での扱い |
|---|---|---|---|---|
| D-1 | Profile の GUID の置き場所 | 03 D-ENG-10（GUID ＋ サイドカーの `.meta`） | 03 D-VOL-07 の JSON の例（本体に `guid` がある） | 両方そのまま書いた。X-13-05 に載せた |
| D-2 | Layer を Volume の LayerMask に使うか | 04 Q-PLC-04（06 §3.2 で採用） | 03 D-VOL-05（`Volume` のフィールドに LayerMask が無い） | 両方そのまま書いた。X-13-01 に載せた |

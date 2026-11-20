# 未確定事項: 30 Lighting ウィンドウと Game View

| 項目 | 内容 |
|---|---|
| 対象 | [仕様書/30_LightingとGameView.md](../../仕様書/エディタ/30_LightingとGameView.md) |
| 作成日 | 2026-11-20 |
| 注意 | 「案」は、参考の下書き（`docs\notes\B_acceptance_criteria.md`）の提案で、決定ではない。利用者が決めるまで、仕様書には書かない |

## 項目

### N-30-01 FR-LGT-01 の受け入れ条件（S-13 と同じ見た目）

- 論点: 01 の条件は「S-13 と同じ見た目（L3）」。U-03-1 により、替えられるものは数値の条件に替え、残りだけ L3。UI 自動化は導入が決まった（U-03-6）が、範囲は未決。
- 選択肢（B の G-2 の案）: UI 自動化で、S-13 の要素（Sky、Sun Source、Environment Intensity、Reflection Intensity）が存在し、並びと名前が 02 のとおり。編集の往復（値を変えて保存し、読み込み直して一致）は ViewModel テスト。画素の見た目は判定しない。
- 推奨: B の案どおり。
- なぜ未確定か: UI 自動化の範囲が未決。「要素の存在と並びで足りるか」の確認（B の N-18）も無い。
- 決まったら入る場所: 仕様書 30 の FR-LGT-01 の受け入れ条件。

### N-30-02 Sky の種類の中身

- 論点: S-13 は Sky の種類を「Physically Based Sky / Cubemap / Color」としている。読んだ範囲では、Cubemap と Color の空を作る要件が見つからない（FR-RND-05 は Physically Based Sky のオーバーライドと大気散乱だけ。D-RND-06 も大気散乱）。`FR-RND` の全文は、この担当の範囲外で、本文を全部は読んでいない。
- 選択肢: 3 種類とも作る / Physically Based Sky だけにする（S-13 の記述を直す）。
- 推奨: なし。
- なぜ未確定か: 決定が無い。推測しない。
- 決まったら入る場所: 仕様書 30 の FR-LGT-01 と S-13、[12_描画](../../仕様書/描画/12_描画.md)。

### N-30-03 Lighting ウィンドウの値の一致の判定方法と、Lighting ウィンドウができるまでの環境設定の置き場所

- 論点: (1) FR-LGT-02、03 の「表示の値が一致する」を、ViewModel の値の比較で判定するか、UI 自動化で行うか。(2) Environment の項目（Sun Source、Environment Intensity、Reflection Intensity）は、大気散乱の空と環境光（FR-RND-05）と Time Of Day（FR-TOD）で使われるはずだが、Lighting ウィンドウは Surface Cache GI のあとに作る（Realtime GI と Active Override が Surface Cache GI を要る）。Lighting ウィンドウができるまで、これらをどこで設定するか（Volume のオーバーライド、Time Of Day の Sun Source、など）が決まっていない。
- 選択肢: (1) B の案: 値の取得を ViewModel テストで確かめ、UI 自動化は要素の存在だけ。(2) Lighting ウィンドウを Surface Cache GI のあとに作るまま / Environment（FR-LGT-01）だけを、大気散乱の空と環境光（FR-RND-05）のあとに先に作る / Lighting ウィンドウができるまでは別の場所。
- 推奨: (1) は B の案。(2) はなし。
- なぜ未確定か: (1) UI 自動化の範囲が未決。(2) 決定が無く、01 は Lighting ウィンドウを Surface Cache GI と同じ節に置くだけ。矛盾とは断定できないので、確認事項として置く。
- 決まったら入る場所: 仕様書 30 の FR-LGT-01〜03 の受け入れ条件。作る順番が変わるなら [実装計画](../../実装計画.md)。

## 食い違い

### K-30-01 Game View のカメラの指定

- 食い違う記述: 01 の FR-GV-01 は「メインカメラの出力」。02 の S-12 には、`Camera [Main Camera v]` のドロップダウンがあり、複数のカメラから選べるように見える。
- 扱い: どちらかに決めず、仕様書には 01 の本文（メインカメラの出力）と S-12 の図の両方をそのまま載せた。ドロップダウンの選択肢（メインカメラのみか、複数のカメラか）は、決められていない。
- 決まったら入る場所: 仕様書 30 の FR-GV-01 と S-12。

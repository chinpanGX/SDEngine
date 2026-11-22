# FR-TOD-02 時刻による太陽の向きの決定

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2 と注、D-TOD-02、D-TOD-03、Q-TOD-06）、D-ECS-09、D-ENG-52、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 時刻 0 / 0.25 / 0.5 / 0.75 での太陽の向きと、1.0 をまたぐときの CPU テスト。
2. 太陽の方向ベクトルは、式の値（double で計算）と成分ごとに ≤ 1e-5（D-TST-04 の「Volume のブレンド（CPU）」と同じ種類の CPU どうしの比較）。

式（要件の本文）: 左手系・Y-up（D-CNV-01）、+X を東、+Z を北。時刻 t、Orbit Tilt を τ として、φ = 2π(t − 0.25)、太陽の方向（地面から太陽へ）s = (cos φ, sin φ·cos τ, −sin φ·sin τ)。Sun Source の Directional Light の向き（光の進む向き）は −s。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/TimeOfDayMath.h/.cpp` | `ComputeSunDirection(time, orbit_tilt_degrees)`、`AdvanceTimeOfDay(time, delta_seconds, day_length)` | 上の式と、時刻の進め方（1 フレームに（経過時間 × Time Scale）/ Day Length。1.0 を超えたら 0.0 に戻す。§2 の注）。角度はデータが度、計算はラジアン（[02_規約](../../仕様書/基盤/02_規約.md)） |
| Scene | `Scene/Systems/TimeOfDaySystem.h/.cpp` | `SDEngine::Scene::TimeOfDaySystem` | 再生中は時刻を進める。停止中は進めず、スライダーで変えた時刻に向きだけ合わせる（D-TOD-03。動く時の区別は「常に」にし、時刻を進めるのは再生中だけ。D-ECS-09）。Sun Source の Directional Light の Transform の +Z（前方。光の進む向き）を −s に向ける（Unity と同じ）。Time Of Day が 2 つ以上あるときは Hierarchy の順で最初の 1 つだけを使い、Sun Source が Directional Light でないときは向きを変えない。どちらも Console に警告を 1 回出す（FR-TOD-01 の決めたこと）。自己登録（FR-ECS-03）。毎フレーム通るのでヒープを確保しない（D-ENG-37） |
| EditorLink | エディタとの通信の受け口（D-ENG-52） | — | 再生中に進んだ時刻を、表示のためにエディタに返す（Q-TOD-06）。メッセージの形は [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) に合わせる |
| Editor.Core | Inspector の Time の欄 | — | 返ってきた時刻でスライダーを動かす。エディタが持つデータと Undo の履歴は書き換えない（Q-TOD-06） |
| Tests | `Tests/Runtime.Tests/Scene/TimeOfDayMathTests.cpp` | — | 受け入れ条件 1、2。期待値は同じ式を double で計算する |
| Tests | `Tests/Runtime.Tests/Scene/TimeOfDaySystemTests.cpp` | — | 停止中は時刻が進まないこと、Sun Source のライトの Transform の +Z が −s になること、2 つ以上あるときに最初の 1 つだけが効くこと、Directional Light でないときに向きが変わらないこと（CPU） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 0 / 0.25 / 0.5 / 0.75 と 1.0 をまたぐとき | `TimeOfDayMathTests`: 4 つの時刻の向きと、0.99 付近から進めて 0.0 側に戻ったときの時刻と向き | `Build/test-log.txt` の doctest の結果 |
| 2. 成分ごとに ≤ 1e-5 | 同上。Orbit Tilt は既定の 35° と 0° の 2 通り | 同上 |
| （関連）システムの扱い | `TimeOfDaySystemTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）エディタへの時刻の返送 | 再生中にスライダーが動き、停止後にエディタのデータが再生前のままであることを手で確かめ、スクリーンショットを残す（合否には入れない） | スクリーンショット |
| （規約）毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Time Of Day コンポーネント（FR-TOD-01）
- システムの自己登録と毎フレーム実行（FR-ECS-03）、親子関係と Transform システム（FR-ECS-02）
- 再生と停止（FR-TIME-02）、経過時間と Time Scale（FR-TIME-03）
- 影（CSM・シャドウアトラス）（FR-RND-04。Directional Light）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Directional Light の向きは、Unity と同じく、ライトの Transform の +Z（前方）を光の進む向きとする。「影（CSM・シャドウアトラス）」（FR-RND-04）で作った形と違えば、そちらに合わせて報告する。

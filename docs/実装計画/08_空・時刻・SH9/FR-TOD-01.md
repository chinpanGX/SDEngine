# FR-TOD-01 Time Of Day コンポーネント

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2、S-16、D-TOD-01、D-TOD-03、D-TOD-04、Q-TOD-05）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4（型情報の中身）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。
2. 保存 → 読み込みの往復（D-TST-04: シリアライズの往復は完全一致）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/Components/TimeOfDay.h/.cpp` | `SDEngine::Scene::TimeOfDay` | データだけのコンポーネント（D-ECS-05）。`time`（0.0〜1.0。0.0 が 0 時、1.0 が 24 時。D-TOD-01）、`day_length`（秒、既定 120。Q-TOD-05）、`sun_source`（Directional Light のエンティティ参照）、`orbit_tilt`（度、0〜89、既定 35） |
| Scene | 同上 | 型情報の自己登録（FR-ECS-05 のマクロ） | メタ情報: `time` は `range`（0〜1。Inspector でスライダー）、`day_length` は `min` と `unit`（sec）、`orbit_tilt` は `range`（0〜89）と `unit`（deg）、`sun_source` は `{"kind":"entity","requires":["Light"]}`（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4） |
| Editor.Core | （作らない） | — | Inspector は型情報から組み立てる（FR-INS-03）。停止中も時刻を動かせる（D-TOD-03）。動かしたときに空と影が変わるのは FR-TOD-02、03。2 つ以上あるときと、Sun Source が Directional Light でないときの扱いは、決めたことのとおり FR-TOD-02 のシステムで行う |
| Tests | `Tests/Editor.Tests/Inspector/TimeOfDayInspectorTests.cs` | — | 受け入れ条件 1: 4 つの欄の種類（0〜1 のスライダー、数値、参照、数値）、名前（Time、Day Length、Sun Source、Orbit Tilt。S-16）、既定値、停止中に時刻を変えられること |
| Tests | `Tests/Editor.Tests/Scene/TimeOfDaySerializationTests.cs` | — | 受け入れ条件 2: 保存 → 読み込みで完全一致 |
| Tests | `Tests/Runtime.Tests/Scene/TimeOfDayTests.cpp` | — | C++ の構造体の既定値と型情報の既定値の一致（FR-INS-03 の受け入れ条件の形） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `TimeOfDayInspectorTests`（xUnit） | `Build/test-log.txt` の xUnit の結果 |
| 2. 保存 → 読み込みの往復が完全一致 | `TimeOfDaySerializationTests`: 既定値と、すべての欄を変えた値の 2 通りで往復する | 同上 |
| （規約）既定値の一致 | `TimeOfDayTests`（doctest） | `Build/test-log.txt` の doctest の結果 |

### 先に要るもの

- エンティティとコンポーネントの構造（FR-ECS-01）、コンポーネントの型情報（Reflection）登録（FR-ECS-05）、エディタ側のデータ保持（FR-ECS-06）
- 型情報からの自動表示（FR-INS-03）、Add Component（FR-INS-04）
- シーンの保存と読み込み（FR-EDT-09）
- あとから足す機能のコンポーネント化（FR-ECS-07）の決まりに従う

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Time Of Day が 1 つのシーンに 2 つ以上あるとき: 足すことは止めず、システムは最初の 1 つ（Hierarchy の順）だけを使い、Console に警告を 1 回出す。システムの側なので「時刻による太陽の向きの決定」（FR-TOD-02）で作る。
- Sun Source が Directional Light 以外の Light を指したとき: システムは向きを変えず、Console に警告を 1 回出す（FR-TOD-02 で作る）。
- 空と環境光が使う太陽は Lighting の Sun Source で、Time Of Day の `sun_source` は Time Of Day が回すライト（D-TOD-04）。

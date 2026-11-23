# FR-TOD-02 時刻による太陽の向きの決定

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2 と注、D-TOD-02、D-TOD-03、Q-TOD-06）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §3.4（ランタイムのシステムの結果はエディタのデータに書かない）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表、決定記録（D-ECS-09、D-ENG-37、D-ENG-52、D-ENG-62 (7)）、[coding-style](../../rules/coding-style.md) から作った。名前は 03 の作業の計画（`SDENGINE_SYSTEM`、`SystemRunMode`、`SystemContext`、`Transform`、`UpdateTransforms`、`EditorLink`）と、前の要件「Time Of Day コンポーネント」（FR-TOD-01）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 時刻 0 / 0.25 / 0.5 / 0.75 での太陽の向きと、1.0 をまたぐときの CPU テスト。
2. 太陽の方向ベクトルは、式の値（double で計算）と成分ごとに ≤ 1e-5（D-TST-04 の「Volume のブレンド（CPU）」と同じ種類の CPU どうしの比較）。

式（要件の本文）: 左手系・Y-up（D-CNV-01）、+X を東、+Z を北。時刻 t、Orbit Tilt を τ として、φ = 2π(t − 0.25)、太陽の方向（地面から太陽へ）s = (cos φ, sin φ·cos τ, −sin φ·sin τ)。Sun Source の Directional Light の向き（光の進む向き）は −s。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/TimeOfDayMath.h/.cpp` | `SDEngine::Scene::ComputeSunDirection(float time, float orbit_tilt_degrees)` | 上の式。`Float3` を返す。角度はデータが度、計算はラジアン（[02_規約](../../仕様書/基盤/02_規約.md)）。float で計算する |
| Scene | 同上 | `SDEngine::Scene::AdvanceTimeOfDay(float time, float delta_seconds, float day_length)` | 時刻の進め方（1 フレームに（経過時間 × Time Scale）/ Day Length。§2 の注）。1.0 を超えたら 0.0 側に戻す（`t − floor(t)`。1 フレームで 1 日以上進んでも 0〜1 に収める）。経過時間には Time Scale を掛けたもの（`SystemContext` の値。FR-TIME-03）を渡す |
| Scene | 同上 | `SDEngine::Scene::ComputeSunLightRotation(Float3 sun_direction)` | ライトの Transform の +Z（前方。光の進む向き）を −s に向けるクォータニオン（Unity と同じ）。ロールの決め方は決めたこと 1 |
| Scene | `Scene/Systems/TimeOfDaySystem.h/.cpp` | `SDEngine::Scene::TimeOfDaySystem` | `SDENGINE_SYSTEM` で Simulation の段階、`SystemRunMode::Always` で登録し、`TransformSystem` の前に置く（`before`）。再生中は時刻を進め、停止中は進めずに、今の時刻に向きだけ合わせる（D-TOD-03、D-ECS-09）。Sun Source の Directional Light の Transform の回転を書き換える。Time Of Day が 2 つ以上あるときは Hierarchy の順（根から深さ優先。D-ENG-62 (7)）で最初の 1 つだけを使い、Sun Source が Directional Light でないときは向きを変えない。どちらも Console に警告を 1 回出す（FR-TOD-01 の決めたこと）。同じ状態が続くあいだは繰り返さず、状態が直ったら次に起きたときにまた出す。毎フレーム通るのでヒープを確保しない（D-ENG-37） |
| EditorLink | `Runtime/EditorLink/`（変更。通信の層。D-ENG-52 の (1)） | 時刻の返送 | 再生中に進んだ時刻を、表示のためにエディタに返す（Q-TOD-06）。メッセージは `PlayValues`、送るのは 0.1 秒ごと（決めたこと 2） |
| Editor.Core | Inspector の Time の欄（FR-INS-03 の組み立て。変更） | — | 再生中は、返ってきた時刻でスライダーの表示だけを動かす。エディタが持つデータと Undo の履歴は書き換えない（Q-TOD-06、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §3.4）。停止したら、エディタのデータの値の表示に戻る |
| Tests | `Tests/Runtime.Tests/Scene/TimeOfDayMathTests.cpp` | — | 受け入れ条件 1、2。期待値は同じ式を double で計算する |
| Tests | `Tests/Runtime.Tests/Scene/TimeOfDaySystemTests.cpp` | — | 停止中は時刻が進まないこと、Sun Source のライトの Transform の +Z が −s になること、2 つ以上あるときに最初の 1 つだけが効いて警告が 1 回出ること、Directional Light でないときに向きが変わらず警告が 1 回出ること（CPU） |
| Tests | `Tests/Editor.Tests/Inspector/TimeOfDayPlaybackDisplayTests.cs` | — | 再生中に時刻のメッセージを受けたとき、スライダーの表示が変わり、エディタのデータと Undo の履歴が変わらないこと |

### 手順

0. 前の要件の形を確かめる: `SystemContext` の経過時間に Time Scale が掛かっているか（FR-TIME-03）、再生の状態の渡し方（FR-TIME-02、`SystemRunner::Run(bool is_playing)`）、Console に警告を出す道（FR-EDT-12、`LogWarning`）、`Transform` の回転の型。Directional Light の向きが Transform の +Z になっているかを、「影（CSM・シャドウアトラス）」（FR-RND-04）のコードで確かめる（決めたこと。違えば報告する）。
1. `ComputeSunDirection` と `AdvanceTimeOfDay` を作る。テストを先に書く（下の 1）。
2. `ComputeSunLightRotation` を作る。テストを先に書く（下の 2）。
3. `TimeOfDaySystem` を作る。テストを先に書く（下の 3）。
4. 時刻の返送のメッセージと、Inspector の表示の切り替えを作る（下の 4）。
5. `RunTests.bat` で、毎フレームのヒープ確保 0（NFR-11）を、Time Of Day を置いたシーンで確かめる。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/TimeOfDayMathTests.cpp（受け入れ条件 1、2）
namespace
{
std::array<double, 3> ExpectedSunDirection(double time, double tilt_degrees)
{
    const double phi = 2.0 * std::numbers::pi * (time - 0.25);
    const double tau = tilt_degrees * std::numbers::pi / 180.0;
    return {std::cos(phi), std::sin(phi) * std::cos(tau), -std::sin(phi) * std::sin(tau)};
}
}

TEST_CASE("sun direction at midnight, sunrise, noon and sunset matches the formula within 1e-5")
{
    for (const float tilt : {35.0f, 0.0f})
    {
        for (const float time : {0.0f, 0.25f, 0.5f, 0.75f})
        {
            const SDEngine::Float3 actual = SDEngine::Scene::ComputeSunDirection(time, tilt);
            const auto expected = ExpectedSunDirection(time, tilt);
            CHECK(std::abs(actual.x - expected[0]) <= 1e-5);
            CHECK(std::abs(actual.y - expected[1]) <= 1e-5);
            CHECK(std::abs(actual.z - expected[2]) <= 1e-5);
        }
    }
    // 意味の確かめ: 0.25 で東の地平（+X）、0.5 で仰角 90° − τ、0.75 で西の地平、0 で真下側
}

TEST_CASE("time wraps to 0 when it passes 1.0 and the direction stays continuous")
{
    const float before = 0.99f;
    const float after = SDEngine::Scene::AdvanceTimeOfDay(before, 3.0f, 120.0f);  // 3 / 120 = 0.025 進む
    CHECK(after == doctest::Approx(0.015f).epsilon(1e-5));
    const auto expected = ExpectedSunDirection(1.015, 35.0);                       // 1.0 をまたいだ式の値
    const SDEngine::Float3 actual = SDEngine::Scene::ComputeSunDirection(after, 35.0f);
    CHECK(std::abs(actual.x - expected[0]) <= 1e-5);
    CHECK(std::abs(actual.y - expected[1]) <= 1e-5);
    CHECK(std::abs(actual.z - expected[2]) <= 1e-5);
}
```

```cpp
// Tests/Runtime.Tests/Scene/TimeOfDaySystemTests.cpp
TEST_CASE("the system points the sun source's +Z along -s and does not advance time while stopped")
{
    SDEngine::Scene::Scene scene;
    const auto light = AddLight(scene, LightType::Directional, 1.0f);
    const auto clock = AddTimeOfDay(scene, {.time = 0.5f, .day_length = 120.0f, .sun_source = light, .orbit_tilt = 35.0f});
    RunTimeOfDaySystem(scene, {.delta_seconds = 1.0f, .is_playing = false});
    CHECK(GetTimeOfDay(scene, clock).time == 0.5f);
    const SDEngine::Float3 forward = Rotate(GetTransform(scene, light).local_rotation, {0, 0, 1});
    const SDEngine::Float3 sun = SDEngine::Scene::ComputeSunDirection(0.5f, 35.0f);
    CHECK(MaxAbsDifference(forward, -sun) <= 1e-5f);
}

TEST_CASE("only the first time of day in hierarchy order is used and a warning is logged once")
{
    // 2 つ置いて 3 フレーム回す: 2 つ目の Sun Source のライトは回らず、警告は 1 件だけ
}

TEST_CASE("a sun source that is not a directional light is left unchanged and warned once")
{
    // Point Light を指す: Transform が変わらず、警告は 1 件だけ。Directional に替えると回り始める
}
```

```csharp
// Tests/Editor.Tests/Inspector/TimeOfDayPlaybackDisplayTests.cs（Q-TOD-06）
[Fact]
public void PlaybackTimeMovesTheSliderButNotTheEditorData()
{
    // 再生中に時刻のメッセージ（0.3）を受けると、Time の行の表示が 0.3 になる。
    // エディタのデータの time は再生前の値のまま、Undo のスタックは空のまま。停止すると表示が元の値に戻る
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 許容値（1e-5）は `Tests/tolerances.json`（FR-TST-01）の「時刻と太陽の向き」の行から読む。
- 警告の件数は、ログの受け口（FR-EDT-12）をテストで差し替えて数える。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 0 / 0.25 / 0.5 / 0.75 と 1.0 をまたぐとき | `TimeOfDayMathTests`: 4 つの時刻の向きと、0.99 から進めて 0.0 側に戻ったときの時刻と向き | `Build/test-log.txt` の doctest の結果 |
| 2. 成分ごとに ≤ 1e-5 | 同上。Orbit Tilt は既定の 35° と 0° の 2 通り | 同上 |
| （関連）システムの扱い | `TimeOfDaySystemTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）エディタへの時刻の返送 | `TimeOfDayPlaybackDisplayTests`（xUnit）。加えて、再生中にスライダーが動き、停止後にエディタのデータが再生前のままであることを手で確かめ、スクリーンショットを残す（合否には入れない） | `Build/test-log.txt` の xUnit の結果、スクリーンショット |
| （規約）毎フレームのヒープ確保 0（NFR-11）、自分のコードの警告 0 | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- Time Of Day コンポーネント（FR-TOD-01）
- システムの自己登録と毎フレーム実行（FR-ECS-03）、親子関係と Transform システム（FR-ECS-02）
- 再生と停止（FR-TIME-02）、経過時間と Time Scale（FR-TIME-03）
- 影（CSM・シャドウアトラス）（FR-RND-04。Directional Light）

### 実装で確かめること

- `TimeOfDaySystem` を `TransformSystem` の前に置くと、同じフレームのワールド行列にライトの向きが入る。段階と前後の指定がこの形で組めるかを、`BuildSchedule` の結果で確かめる。
- Sun Source のライトが子のエンティティのとき、書き換えるのはローカルの回転なので、親の回転を打ち消す必要がある。親を持つライトを Sun Source にしたときの向きを確かめ、親の回転を打ち消して −s に合わせる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Directional Light の向きは、Unity と同じく、ライトの Transform の +Z（前方）を光の進む向きとする。「影（CSM・シャドウアトラス）」（FR-RND-04）で作った形と違えば、そちらに合わせて報告する。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

1. 自己解決（D-PH-31）: ロールは Unity の `Quaternion.LookRotation(−s, +Y)` と同じにする。−s と +Y がほぼ平行（内積の絶対値が 0.9999 を超える）のときは、上向きの基準を +Z にする。CSM のライトのビュー（FR-RND-04 の `CascadedShadowSetup`）も、この関数の回転から作り、ロールの基準を 1 か所にする。テクセルスナップは、ライトのビューの軸の上で行うので、ロールが時刻とともに連続して変わるあいだも、1 フレームの中ではずれない（基準を切り替える瞬間だけ影の格子が回る）。理由: Unity のシーンと同じ向きになり、基準の切り替えの値を変えるときも 1 つの関数で済む。
2. 自己解決（D-PH-31）: ランタイムのシステムの結果を表示のためにエディタへ返すメッセージ `PlayValues{values: [{entity, component, field, value}]}` を 1 つ足す（C++ の登録から `protocol.json` に出る。21_通信と同期 の「足すメッセージ」の注には作るときに足す）。送るのは再生中（Playing）だけで、0.1 秒ごと（`Stats` の 10 Hz と同じ上限）に、変わった値だけをまとめて送る。エディタは Inspector の表示にだけ使い、エディタのデータと Undo には書かない（21 §3.4 の再生状態ごとの書き込み者の表のとおり）。停止で全体送り直しをすると、表示もエディタのデータに戻る。理由: 時刻のほかに Animator の Current Clip など、ランタイムが進める値を同じメッセージで返せる。

# FR-PLAY-03 再生中のカメラ

| 項目 | 内容 |
|---|---|
| まとまり | [11 再生中の操作](../11_再生中の操作.md) |
| 仕様書 | [31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) §2）、D-PLAY-02、D-PLAY-03、D-EDT-14、D-ECS-06、D-ECS-07、D-ECS-09、D-CNV-01（左手系、Y-up、メートル）、D-ENG-37、[実装で確定すること](../../仕様書/実装で確定すること.md) §1.3 の暫定値、[coding-style](../../rules/coding-style.md) から作った。コンポーネントとエンティティの参照は FR-ECS-05 の `SDENGINE_COMPONENT`、`EntityRef`、参照の欄は「アセット参照とエンティティ参照の欄」（FR-INS-07）の `EntityReferenceFieldViewModel`、入力は FR-PLAY-01 の `PlayInput`、Transform は「親子関係と Transform システム」（FR-ECS-02）の `UpdateTransforms`、ランタイム専用の状態の置き方は FR-ANIM-02 の `AnimatorPlaybackState`（`runtimeOnly`）に合わせた。

### 受け入れ条件（仕様書のまま）

CPU テスト: 入力（右ドラッグの移動量、ホイールの量）を注入し、システムを 1 回動かした結果を比べる。

1. Orbit Camera を付けたカメラの Transform が、上の暫定値から計算した期待値と一致する（CPU どうしの比較。許容値は FR-ANIM-02 と同じ ≤ 1e-5）。
2. 上下の角度と距離が範囲に収まる。
3. Orbit Camera を外すと、入力を注入しても Transform が変わらない。

暫定値（仕様書の要件の欄）: 中心は Target（空なら最初の Animator を持つエンティティ）のルートの位置 + 上へ 1.0 m。左右の回転は制限なし、上下は −10°〜+80°。ドラッグ 1 画素で 0.25°。距離は 1.0〜10 m、初期値は再生開始時のカメラの位置から計算する（範囲に収める）。ホイール 1 刻みで、距離 × 0.9（寄る）/ ÷ 0.9（離れる）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/OrbitCamera.h`、`Scene/EngineComponents.cpp`（足す） | `SDEngine::Scene::OrbitCamera` | カメラに付けるコンポーネント。項目は `target`（`EntityRef`。空を許す）だけ。`SDENGINE_COMPONENT` で登録し、クラス ID は 114（D-ENG-59 (A)）。Add Component の一覧に入る。Inspector の行はエンティティの参照の欄（FR-INS-07）で出る |
| Scene | `Scene/OrbitCameraMath.h/.cpp` | `SDEngine::Scene::OrbitSettings`、`OrbitAngles`、`ComputeOrbitTransform()`、`ComputeInitialOrbit()`、`ApplyOrbitInput()` | 暫定値は `OrbitSettings` の既定値の 1 か所に置く（`pivot_height` 1.0 m、`pitch_min` −10°、`pitch_max` +80°、`degrees_per_pixel` 0.25、`distance_min` 1.0 m、`distance_max` 10 m、`wheel_factor` 0.9）。`ComputeOrbitTransform(center, angles)` は、中心から (yaw, pitch, distance) の位置と、中心を向く回転を返す。`ComputeInitialOrbit(camera_position, center)` は再生開始時の角度と距離を求めて範囲に収める。`ApplyOrbitInput(angles, mouse_delta, wheel_steps, settings)` は角度と距離を変えて収める |
| Scene | `Scene/OrbitCameraState.h` | `SDEngine::Scene::OrbitCameraState` | 再生中だけ持つ `OrbitAngles`（yaw、pitch、distance）。ランタイム専用（`runtimeOnly`）で、型情報に載せず、エディタに送らず保存もしない（決めたこと 1）。停止すると、エディタのデータの送り直しで消える（D-EDT-14） |
| Scene | `Scene/OrbitCameraSystem.h/.cpp` | `SDEngine::Scene::OrbitCameraSystem` | C++ の ECS のシステム（D-PLAY-03）。`SDENGINE_SYSTEM` で、段階は Simulation、`after = "AnimatorSystem"`、`before = "TransformSystem"`（D-ECS-07）、動く時の区別は「再生中だけ」（D-ECS-09 の既定）。`OrbitCamera` と `Camera` と `Transform` を持つエンティティについて、`OrbitCameraState` が無ければ `ComputeInitialOrbit` で作り、`PlayInput` の右ボタンが押されているときの `mouse_delta` と、`wheel_steps` で角度と距離を変え、Transform を書く |
| Scene | `Scene/OrbitCameraSystem.cpp` | `FindOrbitCenter()` | 中心は、Target のエンティティ（空なら、Hierarchy の並び順で最初の `Animator` を持つエンティティ。決めたこと 2）のワールドの位置 + (0, 1.0, 0)。どちらも無いときは、そのフレームの Transform を書かない（決めたこと 4） |
| テスト | `Tests/Runtime.Tests/Scene/OrbitCameraMathTests.cpp` | — | 式の単体のテスト。期待値は double で別に計算する |
| テスト | `Tests/Runtime.Tests/Scene/OrbitCameraSystemTests.cpp` | — | 受け入れ条件 1〜3 |

- 毎フレームの処理なので、定常状態でヒープを確保しない（D-ENG-37、NFR-11）。`OrbitCameraState` の追加は、再生を始めた初めのフレームだけ。
- 角度の向き: 左手系、Y-up（D-CNV-01）。yaw は +Y 軸まわり、yaw 0 でカメラは中心の −Z 側（中心から見て −Z 方向）にいる。pitch が正のとき、カメラは中心より上にいて見下ろす。ドラッグの右（+x）で yaw が増え、上（−y。画面の座標は下向きが正）で pitch が増える（決めたこと 3）。

### 手順

1. `OrbitSettings` と `OrbitCameraMath` の関数を作る。テストを先に書く（下の 1）。
2. `OrbitCamera` と `OrbitCameraState` を作って登録し、C# の生成物を作り直す。
3. `OrbitCameraSystem` と `FindOrbitCenter` を作り、テスト（下の 2）を通す。
4. 起動時の順番のログで、`AnimatorSystem` → `OrbitCameraSystem` → `TransformSystem` の順に並ぶことを確かめる。
5. `--count-allocations --play` で毎フレームのヒープ確保が 0 であることを確かめる。
6. 暫定値は [99_人の確認](../99_人の確認.md) の最後の確認で決める（実装で確定すること §1.3）。値を変えるときは `OrbitSettings` の既定値と仕様書を直す。

### テストコード

```cpp
// 1. Tests/Runtime.Tests/Scene/OrbitCameraMathTests.cpp
TEST_CASE("orbit transform places the camera at distance from the pivot and looks at it")
{
    using namespace SDEngine::Scene;
    const OrbitAngles angles{.yaw_degrees = 30.0f, .pitch_degrees = 20.0f, .distance = 4.0f};
    const auto transform = ComputeOrbitTransform({0.0f, 1.0f, 0.0f}, angles);
    const auto expected = Reference::OrbitPositionDouble({0.0, 1.0, 0.0}, 30.0, 20.0, 4.0);
    CHECK(Reference::Distance(transform.position, expected) <= 1e-5);
    CHECK(Reference::AngleBetween(transform.Forward(), Reference::Normalize(Reference::Sub({0.0, 1.0, 0.0}, expected))) <= 1e-5);
}

TEST_CASE("drag of one pixel turns by 0.25 degrees and wheel scales the distance by 0.9")
{
    // mouse_delta (8, -4) → yaw +2°、pitch +1°。wheel +1 → distance × 0.9、wheel −1 → ÷ 0.9
}

TEST_CASE("pitch and distance are clamped and yaw is not")  // 2
{
    using namespace SDEngine::Scene;
    const OrbitSettings settings;
    auto angles = ApplyOrbitInput({0.0f, 0.0f, 5.0f}, {100000, -100000}, +100, settings);
    CHECK(angles.pitch_degrees == doctest::Approx(80.0f));
    CHECK(angles.distance == doctest::Approx(1.0f));
    angles = ApplyOrbitInput({0.0f, 0.0f, 5.0f}, {0, 100000}, -100, settings);
    CHECK(angles.pitch_degrees == doctest::Approx(-10.0f));
    CHECK(angles.distance == doctest::Approx(10.0f));
    CHECK(ApplyOrbitInput({0.0f, 0.0f, 5.0f}, {4000, 0}, 0, settings).yaw_degrees == doctest::Approx(1000.0f));  // 制限なし
}

TEST_CASE("initial orbit is computed from the camera position and clamped into range")
{
    // 中心から 20 m 離れ、真上から 89° で見下ろす位置 → distance 10、pitch 80 に収まる
}

// 2. Tests/Runtime.Tests/Scene/OrbitCameraSystemTests.cpp
TEST_CASE("orbit camera system moves the camera to the expected transform")  // 1
{
    OrbitFixture fixture;   // キャラクター（Animator）を原点、カメラを (0, 1.5, -5) に置き、Target を空にする
    fixture.play_input.right_button = true;
    fixture.play_input.mouse_delta = {40, -20};
    fixture.play_input.wheel_steps = 1;
    fixture.RunOrbitCameraSystem();
    const auto expected = Reference::OrbitFromStartDouble({0.0, 1.5, -5.0}, {0.0, 1.0, 0.0}, {40, -20}, 1);
    CHECK(Reference::Distance(fixture.CameraPosition(), expected.position) <= 1e-5);
    CHECK(Reference::RotationError(fixture.CameraRotation(), expected.rotation) <= 1e-5);
}

TEST_CASE("an empty Target uses the first entity with an Animator in Hierarchy order")
{
    // Animator を持つエンティティを 2 つ置き、Hierarchy の並び順で先のものが中心になる
}

TEST_CASE("removing Orbit Camera stops the motion and moving it drives the other camera")  // 3
{
    // 外して注入 → Transform が変わらない。別のカメラに付ける → そちらが動く
}

TEST_CASE("mouse motion without the right button does not turn the camera")
{
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Transform が期待値と ≤ 1e-5 | `OrbitCameraSystemTests`（L1）: 右ドラッグ（x、y の画素数）とホイールを注入し、1 回動かした Transform を、暫定値から double で計算した期待値と比べる。Target が空で Animator を持つエンティティが 2 つあるとき、Hierarchy の並び順で先のものが中心になることも確かめる | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行、`Build/test-log.txt` |
| 2. 上下の角度と距離が範囲内 | `OrbitCameraMathTests`（L1）: 大きなドラッグとホイールを注入し、上下が −10°〜+80°、距離が 1.0〜10 m に収まることを確かめる。初期値が範囲の外になる置き方も確かめる | 同上 |
| 3. 外すと変わらない | `OrbitCameraSystemTests`: `OrbitCamera` を外して注入し、Transform が変わらないことを確かめる。別のカメラに付け替えると、そちらが動くことも確かめる | 同上 |
| （共通）ヒープ確保 | 毎フレームのヒープ確保 0（NFR-11。`Runtime.exe --count-allocations --play`、Release） | `Build/test-results.txt` |

- 細目の暫定値は、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### 先に要るもの

- 再生中の入力の受け取り（FR-PLAY-01）
- 親子関係と Transform システム（FR-ECS-02）
- Animator コンポーネントとボーン更新（FR-ANIM-02。Target が空のときの中心）
- コンポーネントの型情報（Reflection）登録（FR-ECS-05。エンティティの参照の欄）、Add Component（FR-INS-04）、アセット参照とエンティティ参照の欄（FR-INS-07）

### 実装で確かめること

- Target のワールドの位置を、そのフレームの `UpdateTransforms` の前に読むので、前のフレームの値になる。キャラクターのルートは動かない（Hips が動く）ので 1 フレームの遅れは見えないはずだが、ルートを動かすシーンで揺れが見えたら、`OrbitCameraSystem` を Presentation の段階の初めに移すかを確かめる。
- pitch が +80° に近いときの向きの計算（上向きのベクトルとの外積が小さくなる）で、回転が不安定にならないか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 再生中だけ持つ角度と距離は、型情報に登録しない、ランタイムだけのコンポーネントに置く。再生中のクリップの切り替え（FR-ANIM-04）の状態と同じ置き方にする。
2. Target が空のときの「最初の Animator を持つエンティティ」は、Hierarchy の並び順で最初のものにする。毎回同じ結果になり、利用者にも分かる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: 角度の向きは、yaw 0 でカメラが中心の −Z 側（Unity の既定のカメラと同じく +Z を見る）、ドラッグの右で yaw が増え（中心のまわりを右へ回る）、上へのドラッグで pitch が増える（見下ろす）。向きは `ApplyOrbitInput` の符号の 1 か所で決める。理由: Unity の Scene View の右ドラッグの見回しと同じ感覚になり、逆にしたくなっても符号を変えるだけで済む。
4. 自己解決（D-PH-31）: Target が空で Animator を持つエンティティも無いとき、または Target の参照先が消えたときは、そのフレームはカメラの Transform を書かず、警告を 1 回だけ出す（FR-ANIM-04 と同じ出し方）。理由: シーンを組み立て途中でも再生でき、中心の決め方を変えるときも `FindOrbitCenter` の 1 か所で済む。
5. 自己解決（D-PH-31）: 暫定値は `OrbitSettings` の既定値に置き、コンポーネントの項目にはしない（Inspector に出さない）。理由: 仕様書の項目は Target だけで、最後の人の確認で値を決めたあとに Inspector に出すことになっても、`OrbitCamera` に `OrbitSettings` のフィールドを移すだけで済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

6. `--count-allocations --play` の `--play`（起動したら再生の状態にする）は、表でいちばん前にそれを使う「Animator コンポーネントとボーン更新」（FR-ANIM-02。07）で最小の形を作ったものを使う。この要件では足さない（デモ v1（FR-DEMO-01）は、`--frames` を省いたときのフレーム数だけを足す）。理由: ヒープ確保の確認（NFR-11）に要る引数が、表で前の要件でそろう（D-PH-17）。

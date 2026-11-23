# FR-ANIM-04 再生中のクリップの切り替え

| 項目 | 内容 |
|---|---|
| まとまり | [11 再生中の操作](../11_再生中の操作.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、D-ANIM-04、Q-ANIM-04、D-ECS-09、D-EDT-16、D-ENG-37、NFR-11、[coding-style](../../rules/coding-style.md) から作った。再生の状態とシステムは「Animator コンポーネントとボーン更新」（FR-ANIM-02）の作業の計画の `Animator`、`AnimatorPlaybackState`、`AnimatorSystem`、`SampleClip()` に、ログは「ログとシェーダエラーの Console 表示」（FR-EDT-12）の `Core/Log`（`LogInfo`、`LogWarning`、`AddLogSink`）に合わせた。

### 受け入れ条件（仕様書のまま）

CPU テスト:

1. 番号を替えた次の更新で、ボーンの姿勢が、替えた先のクリップの時刻 0 の CPU 参照値と一致する（許容誤差は FR-ANIM-02 と同じ）。
2. 範囲の外の番号にしたとき、ボーンの姿勢が変わらず、警告が 1 件だけ出る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/AnimatorPlaybackState.h`（足す） | `AnimatorPlaybackState::played_clip`、`warned_clip` | 前の更新で再生したクリップの番号（`int32_t`、始めは −1）と、警告を出した Current Clip の値（`std::optional<int32_t>`。決めたこと 2）。FR-ANIM-02 の再生位置と同じく、ランタイム専用（`runtimeOnly`）で、型情報に載せず保存もしない（決めたこと 1） |
| Scene | `Scene/AnimatorSystem.cpp`（足す） | `SDEngine::Scene::ResolveClipSwitch()` | 今の Current Clip と `played_clip` を比べ、違えば再生位置を 0 に戻し、替えた先を先頭から再生する（ブレンドしない。D-ANIM-04）。結果は `ClipSwitchResult`（`Unchanged`、`Switched`、`Invalid`）。`AnimatorSystem` から切り離した関数にして、テストから直接呼べるようにする |
| Scene | 同上 | `AnimatorSystem` の無効な番号の扱い | 番号が範囲の外、Clips が空、要素が空（アセットの参照が無い）のときは、Transform を更新せず、再生位置も進めない。番号を丸めない。同じ Current Clip の値で警告を出していなければ `LogWarning("Animation", ...)` を 1 回出し、`warned_clip` に覚える。有効な番号に戻ったら `warned_clip` を消す |
| Scene | 同上 | `AnimatorSystem` の切り替えのログ | `Switched` のとき、情報のログを 1 行出す。形は「`Animator: <エンティティの名前> clip -> <番号>`」（カテゴリ `Animation`。FR-PLAY-01 の決めたこと 6）。初めの再生（`played_clip` が −1）では出さない |
| テスト | `Tests/Runtime.Tests/Scene/AnimatorClipSwitchTests.cpp` | — | 受け入れ条件 1、2。CPU 参照値は FR-ANIM-02 のテストの参照（double で計算。`ClipSamplerTests` の参照の関数）を使う。ログは `AddLogSink` で受けて数える |

- 毎フレームの処理なので、定常状態でヒープを確保しない（D-ENG-37、NFR-11）。ログの文は固定の大きさの `std::array<char, 256>` に `std::format_to_n` で書く（エンティティの名前が長いときは切る）。
- 動く時の区別は、FR-ANIM-02 の `AnimatorSystem` のまま「再生中だけ」（`SystemRunMode::PlayingOnly`。D-ECS-09）。停止中に Inspector で Current Clip を替えても、次の再生の初めの更新でその番号から始まる（`played_clip` は停止でシーンを送り直すときに消える。D-EDT-14）。

### 手順

1. `ResolveClipSwitch()` の空の関数と、テスト（下の 1）を先に書いて失敗を確かめる。
2. `AnimatorPlaybackState` に 2 つのフィールドを足し、`ResolveClipSwitch()` を書いて、テスト 1 を通す。
3. `AnimatorSystem` の更新の先頭で `ResolveClipSwitch()` を呼び、無効な番号の扱いと 2 つのログを足す。テスト 2、3 を通す。
4. `--count-allocations --play` で `test_animation_pose` を回し、Current Clip を替えても毎フレームのヒープ確保が 0 であることを確かめる。
5. FR-PLAY-01 の UI 自動化のテストが、このログの行で通ることを確かめる（D-PH-16 で FR-PLAY-01、FR-PLAY-02 とそろってから）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/AnimatorClipSwitchTests.cpp
TEST_CASE("switching the clip restarts the new clip from time 0 on the next update")  // 1
{
    AnimatorFixture fixture(TestAssets::DemoCharacter(), {TestAssets::Idle(), TestAssets::Walk()});
    fixture.Update(10, 1.0 / 60.0);                 // クリップ 0 を 10 フレーム進める
    fixture.animator().current_clip = 1;
    fixture.Update(1, 1.0 / 60.0);
    const auto expected = Reference::SamplePoseDouble(TestAssets::Walk(), 0.0);  // FR-ANIM-02 の参照
    for (const auto bone : fixture.HumanoidBones())
    {
        CHECK(Reference::RotationError(fixture.LocalRotation(bone), expected.rotation(bone)) <= 1e-5);
        CHECK(Reference::Distance(fixture.LocalPosition(bone), expected.position(bone)) <= 1e-5);
    }
}

TEST_CASE("an invalid clip index keeps the pose and warns exactly once")  // 2
{
    for (const auto variant : {InvalidClip::OutOfRange, InvalidClip::EmptyList, InvalidClip::EmptyElement})
    {
        AnimatorFixture fixture(TestAssets::DemoCharacter(), {TestAssets::Idle(), TestAssets::Walk()});
        fixture.Update(3, 1.0 / 60.0);
        const auto before = fixture.CapturePose();
        LogCounter warnings(SDEngine::LogLevel::Warning, "Animation");   // AddLogSink で数える
        fixture.MakeInvalid(variant);   // 番号を 5、Clips を空、Clips[0] の参照を空
        fixture.Update(10, 1.0 / 60.0);
        CHECK(fixture.CapturePose() == before);
        CHECK(warnings.count() == 1);
    }
}

TEST_CASE("switching logs one info line in the fixed form")
{
    // current_clip を 0 → 1 → 1 → 0 と替えると、情報のログが "Animator: Character clip -> 1" と
    // "Animator: Character clip -> 0" の 2 行だけ出る。初めの再生では出ない
}

TEST_CASE("returning to a valid index clears the warning so the next invalid index warns again")
{
    // 5 → 1 → 5 で、警告が 2 件
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 次の更新で替えた先の時刻 0 と一致 | `AnimatorClipSwitchTests`（L1）: クリップ 0 を数フレーム進めてから Current Clip を 1 にし、1 回更新した姿勢を、クリップ 1 の t = 0 の CPU 参照値と比べる（回転の成分 ≤ 1e-5、移動 ≤ 1e-5 m） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行、`Build/test-log.txt` |
| 2. 範囲の外で姿勢が変わらず、警告 1 件 | 同じテストで、番号を 5、一覧を空、要素を空にした 3 通りを数フレーム更新し、姿勢が変わらないこと、ログの警告がそれぞれ 1 件だけであることを確かめる | 同上 |
| （補助）切り替えのログ | 同じテストで、情報のログの行の形と数を確かめる（FR-PLAY-01 の UI 自動化のテストが使う） | 同上 |
| （共通）ヒープ確保 | 毎フレームのヒープ確保 0（NFR-11。`Runtime.exe --count-allocations --play`、Release） | `Build/test-results.txt` |

### 先に要るもの

- Animator コンポーネントとボーン更新（FR-ANIM-02）
- アニメーションクリップの読み込み（FR-ANIM-01）
- 再生と停止（FR-TIME-02）
- Game View（FR-GV-01。並びの上で先に作る。17_アニメーションと時刻 §1）
- ログとシェーダエラーの Console 表示（FR-EDT-12）

### 実装で確かめること

- 替えた先のクリップの Humanoid のボーンの結び付け（`AnimatorPlaybackState` のボーンのハンドル）を、切り替えのたびに作り直さずに済むか（同じモデルなら結び付けは同じ。作り直すならヒープを確保しないか）。
- エンティティの名前が `std::string` のとき、ログの文に写すだけで確保が起きないか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 再生中だけ持つ状態（前のクリップの番号、警告を出したかの印）は、型情報（FR-ECS-05）に登録せず、エディタに送らず保存もしない、ランタイムだけのコンポーネントに置く。FR-ANIM-02 の再生位置、再生中のカメラ（FR-PLAY-03）の角度と距離と同じ置き方にする。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

2. 自己解決（D-PH-31）: 再生中だけ持つ状態は、別のコンポーネントを足さず、FR-ANIM-02 の `AnimatorPlaybackState` にフィールドを足す（骨組みの `AnimatorPlayback` の名前は、FR-ANIM-02 の名前に合わせた）。「警告を出したか」は bool ではなく、警告を出した Current Clip の値で持ち、値が変われば新しい無効な番号として 1 回出す。理由: 再生の状態が 1 か所にまとまり、無効な値を何度変えても警告の数え方が 1 つの比較で決まる。
3. 自己解決（D-PH-31）: 切り替えの判定は `ResolveClipSwitch()` の 1 つの関数に置く。あとでブレンド（クロスフェード）を足すときは、この関数の結果に前のクリップと混ぜる時間を足す形にする。理由: D-ANIM-04 の「ブレンドしない」を変える決定が出ても、`AnimatorSystem` の残りを変えずに済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

4. `--count-allocations --play` の `--play`（起動したら再生の状態にする）は、表でいちばん前にそれを使う「Animator コンポーネントとボーン更新」（FR-ANIM-02。07）で最小の形を作ったものを使う。この要件では足さない（デモ v1（FR-DEMO-01）は、`--frames` を省いたときのフレーム数だけを足す）。理由: ヒープ確保の確認（NFR-11）に要る引数が、表で前の要件でそろう（D-PH-17）。

# FR-TIME-03 経過時間と Time Scale

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2。N-17-06）、§4 の S-01（再生ボタンの右の `Time Scale [1]`）、§2 の注記（時刻は 1 フレームに（経過時間 × Time Scale）/ Day Length だけ進む）、規約から作った。FR-ECS-03 の `SystemContext` と FR-TIME-01 の `PlayController` の上に作る。

### 受け入れ条件（仕様書のまま）

1. 固定の経過時間で N フレーム進めた結果が毎回同じになる（CPU テスト）。

あわせて、要件の本文: Time Scale は、システムに渡す経過時間全体に掛かる（時刻もアニメーションも速くなる）。変える画面は、ツールバーの再生ボタンの右に置く数値欄（0〜4、既定 1。S-01）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/FrameTime.h` | `SDEngine::Scene::FrameTime` | システムに渡す時間: `delta_seconds`（Time Scale を掛けたあと）、`frame_index`。`SystemContext` が持つ（FR-ECS-03） |
| Scene | `Scene/GameClock.h/.cpp` | `SDEngine::Scene::GameClock` | `Advance(raw_delta_seconds)` は、渡された経過時間に Time Scale を掛けて `FrameTime` を作る。`SetTimeScale(float)`、`GetTimeScale()`（既定 1）。外から経過時間を渡すので、テストは固定の値で回せる |
| Runtime.exe | `main.cpp`（変える） | — | 毎フレーム、前のフレームからの実際の時間を `GameClock::Advance` に渡し、`SystemRunner` に `FrameTime` を渡す |
| Core（メッセージ） | `Protocol/Messages.h`（足す） | Time Scale を送るメッセージ | 名前と形は「確認したいこと」の 1 |
| Editor.Core | `Playback/PlaybackViewModel.cs`（足す） | `TimeScale` | 数値欄の値。0〜4 に丸め、既定 1（N-17-06）。変わったらランタイムに送る |

- 範囲の丸め（0〜4）はエディタが行う（notes C §8.2 の「固定値のメタ」と同じ考え方）。ランタイムは受け取った値をそのまま使う。
- Time Scale の数値欄を画面に置くのは、メニュー・ツールバー・ステータスバー（FR-EDT-05）。この要件では ViewModel までを作る。
- `GameClock::Advance` は毎フレーム呼ばれるので、ヒープを確保しない（D-ENG-37）。

### 手順

1. `FrameTime`、`GameClock` を作る。Time Scale のテストを先に書く（下の 1）。
2. `SystemContext` に `FrameTime` を持たせ、`SystemRunner` に渡す。
3. 固定の経過時間で N フレーム回した結果が毎回同じになるテストを書く（下の 2。受け入れ条件 1）。
4. メッセージと `PlaybackViewModel.TimeScale` を作り、C# のテストを書く（下の 3）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/GameClockTests.cpp
TEST_CASE("the time scale multiplies the whole delta passed to systems")
{
    SDEngine::Scene::GameClock clock;
    CHECK(clock.Advance(0.5f).delta_seconds == 0.5f);  // 既定は 1
    clock.SetTimeScale(2.0f);
    CHECK(clock.Advance(0.5f).delta_seconds == 1.0f);
    clock.SetTimeScale(0.0f);
    CHECK(clock.Advance(0.5f).delta_seconds == 0.0f);
}

// Tests/Runtime.Tests/Scene/DeterministicStepTests.cpp（受け入れ条件 1）
TEST_CASE("running N frames with a fixed delta gives the same result every time")
{
    constexpr uint32_t FRAME_COUNT = 600;
    constexpr float FIXED_DELTA = 1.0f / 60.0f;
    const auto run = [&]
    {
        TestWorld world(ReadSharedTestData("Scenes/ecs06_three_levels.scene.json"));
        world.SetTimeScale(1.5f);
        world.Play();
        world.RunFrames(FRAME_COUNT, FIXED_DELTA);  // 再生中だけ動くテスト用のシステムが、経過時間で位置を動かす
        return SDEngine::Scene::WriteSceneJson(world.GetScene());
    };
    CHECK(run() == run());  // 文字列（float は 9 桁）が完全に一致する
}
```

```csharp
// Tests/Editor.Tests/Playback/TimeScaleTests.cs
[Theory]
[InlineData(-1.0f, 0.0f)]
[InlineData(1.0f, 1.0f)]
[InlineData(9.0f, 4.0f)]
public void TimeScale_IsClampedToZeroToFour(float input, float expected)
{
    var viewModel = new PlaybackViewModel(_ => { });
    viewModel.TimeScale = input;
    Assert.Equal(expected, viewModel.TimeScale);
}

[Fact]
public void TimeScale_DefaultsToOne_AndSendsTheValueWhenChanged() { /* 既定 1、変えると 1 回送る */ }
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 固定の経過時間で N フレームが毎回同じ | `DeterministicStepTests` | doctest の結果（`Build/test-log.txt`） |
| （本文）Time Scale が経過時間全体に掛かる | `GameClockTests` | doctest の結果 |
| （本文）数値欄 0〜4、既定 1 | `TimeScaleTests` | xUnit の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- 同じ exe の中で 2 回回したときに結果が変わる原因（未初期化の値、`std::unordered_map` の巡回の順に依存する処理）が無いか。上のテストで見つかったら、巡回の順を決める。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **Time Scale をランタイムに送るメッセージ。** notes C §3 の一覧（N-21-01 の初版）に Time Scale のメッセージが無い。おすすめ: 制御のコマンド（`seq` 無し、最新が勝つ）`SetTimeScale{timeScale}` を足す（メッセージの一覧の正は C++ の登録なので、足せば `protocol.json` に出る）。
2. **Time Scale の値を保存するか。** 仕様書に無い。おすすめ: シーンには保存せず、エディタを開いている間だけの値にする（既定 1 で始める）。

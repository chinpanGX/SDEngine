# FR-ECS-03 システムの自己登録と毎フレーム実行

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2）、§3.1 と §3.2 の決定（D-ENV-09、Q-ECS-03、D-ECS-06、D-ECS-07、D-ECS-09、「順番の細目」の 3 行、Q-ECS-04）、[03_非同期処理](../../仕様書/基盤/03_非同期処理.md) の FR-TASK-03（フレームの段階で再開するタスクを、ここでメインループにつなぐ）、規約から作った。FR-ECS-02 の `UpdateTransforms` を最初のシステムとして登録する。

### 受け入れ条件（仕様書のまま）

1. 実行順の CPU テストが通る。
2. 「新しいシステムを足すときに既存ファイルの変更が 0」は、テスト専用のダミーのシステムをテストのアセンブリの中だけに置き、自己登録で見つかることと、実行順の一覧に指定どおりの位置で現れることを L1 で確かめる（許可リストと `git diff` の案は採らない）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/System.h` | `SDEngine::Scene::ISystem`、`SystemContext` | システムの窓口。`Update(SystemContext&)`。`SystemContext` は、そのフレームの `Scene&`（フレームごとに渡す。システムは `Scene&` を持ち続けない。FR-EDT-14 で全体送りのときに `Scene` を持ち替えるため）と、その段階のフレームの時間（FR-TIME-03 で中身を決める。それまでは実際の経過時間とフレーム番号） |
| Scene | `Scene/SystemRegistry.h/.cpp` | `SDEngine::Scene::SystemDesc`、`SystemRunMode`、`SystemRegistry`、`SDENGINE_SYSTEM` | 自己登録のマクロ（D-ENV-09）。登録時に、名前、段階（`SDEngine::FrameTiming` の Initialization / Simulation / Presentation。D-ECS-06、FR-TASK-03 の型を使う）、前後の指定（`before`、`after` のシステム名。D-ECS-07）、動く時の区別（`SystemRunMode::Always`「常に」/ `PlayingOnly`「再生中だけ」。既定は `PlayingOnly`。D-ECS-09）、作る関数を書く |
| Scene | `Scene/SystemSchedule.h/.cpp` | `SDEngine::Scene::SystemSchedule`、`BuildSchedule()`、`ScheduleError` | 起動時に段階ごとの順番を決める。前後の指定で並べたあと、指定で決まらない順番は名前の辞書順（登録順は使わない）。循環、存在しない指定先、別の段階の指定先は、システム名と指定先を `ScheduleError` に入れて返す（20_ECS §3.2「順番の細目」）。`BuildSchedule(std::span<const SystemDesc>)` は表を引数で受ける（テストが自分の表で呼べるように） |
| Scene | `Scene/SystemRunner.h/.cpp` | `SDEngine::Scene::SystemRunner` | 毎フレーム、段階の順にシステムを実行する。各段階の前に、その段階で再開を待つタスクをまとめて再開する（FR-TASK-03）。並列にしない（Q-ECS-04）。`Run(bool is_playing)` は、再生中でないとき `PlayingOnly` のシステムを飛ばす（D-ECS-09。再生の状態は FR-TIME-02 でつなぐ。それまでは Runtime.exe が `true` を渡す）。`GetExecutionOrder()` は段階ごとのシステム名の一覧を返す（テストが使う） |
| Scene | `Scene/TransformSystem.cpp`（足す） | `TransformSystem` | `UpdateTransforms` を Simulation の段階に、`SystemRunMode::Always` で登録する（停止中の編集も画面に出す。D-ECS-09） |
| Runtime.exe | `main.cpp`（変える） | — | 起動時に `BuildSchedule` を呼び、失敗ならエラーをログに書いて終了コード 1。成功なら段階ごとの順番をログに出す（Console への転送は FR-EDT-12）。毎フレーム `SystemRunner` を回す |

- 描画データの取り出しのシステム（FR-ECS-04）も `Always` で登録する（D-ECS-09）。時刻を進める、アニメーションなどは既定の `PlayingOnly`。
- 毎フレームの実行では、ヒープを確保しない（D-ENG-37）。順番の一覧とシステムの実体は起動時に作って持つ。
- 起動時の失敗（循環など）は、呼び出し側がすぐ対処するので `Result<SystemSchedule, ScheduleError>` で返す。

### 手順

1. `SystemDesc`（`SystemRunMode` を含む）、`SystemRegistry`、`SDENGINE_SYSTEM` を作る。
2. `BuildSchedule` を作る。表を引数で渡すテストを先に書く（下の 1）: 前後の指定、辞書順、循環、存在しない指定先、別の段階の指定先。
3. `SystemRunner` を作り、段階の順と、段階の前のタスクの再開と、停止中に `PlayingOnly` が飛ばされることを確かめるテストを書く（下の 2）。
4. テストの exe の中だけにダミーのシステムを置き、自己登録の一覧に現れ、指定どおりの位置に並ぶことを確かめる（下の 3。受け入れ条件 2）。
5. `TransformSystem` を登録し、Runtime.exe のメインループにつなぐ。起動ログに順番が出ることを確かめる。

### テストコード（`Tests/Runtime.Tests/Scene/`）

```cpp
// Scene/SystemScheduleTests.cpp（受け入れ条件 1）
TEST_CASE("systems are ordered by before/after and then by name")
{
    const std::array<SDEngine::Scene::SystemDesc, 3> table = {{
        MakeDesc("Zeta", SDEngine::FrameTiming::Simulation, {}, {}),
        MakeDesc("Alpha", SDEngine::FrameTiming::Simulation, {}, {.after = {"Zeta"}}),
        MakeDesc("Beta", SDEngine::FrameTiming::Simulation, {}, {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    // 指定で決まらない Beta と Zeta は辞書順、Alpha は Zeta の後
    CHECK(schedule->GetOrder(SDEngine::FrameTiming::Simulation) == std::vector<std::string>{"Beta", "Zeta", "Alpha"});
}

TEST_CASE("a cycle, a missing target and a target in another stage are startup errors naming both systems")
{
    // A after B、B after A → error に "A" と "B" が入る
    // A after "Nothing" → error に "A" と "Nothing"
    // A（Simulation）after C（Presentation）→ error に "A" と "C"
}

// Scene/SystemRunnerTests.cpp（受け入れ条件 1）
TEST_CASE("stages run in the order Initialization, Simulation, Presentation every frame")
{
    // 3 つの段階に 1 つずつ置いた記録用のシステムで、2 フレーム回した記録が I, S, P, I, S, P
}

TEST_CASE("when not playing, only systems registered as Always run")
{
    // Always の記録用システム A と、既定（PlayingOnly）の記録用システム P を置く
    // Run(false) の記録は A だけ、Run(true) の記録は A と P（D-ECS-09）
}

TEST_CASE("the run mode defaults to PlayingOnly and TransformSystem is Always")
{
    CHECK(MakeDesc("Any", SDEngine::FrameTiming::Simulation, {}, {}).run_mode == SDEngine::Scene::SystemRunMode::PlayingOnly);
    const auto transform = FindRegisteredSystem("TransformSystem");
    REQUIRE(transform.has_value());
    CHECK(transform->get().run_mode == SDEngine::Scene::SystemRunMode::Always);
}

TEST_CASE("a task waiting for a stage resumes before the systems of that stage")
{
    // WaitForTiming(Simulation) で待つタスクの再開が、Simulation のシステムより前に記録される（FR-TASK-03）
}

// Scene/DummySystems.cpp と Scene/SelfRegistrationTests.cpp（受け入れ条件 2。テストの exe の中だけ）
struct TestDummySystem final : SDEngine::Scene::ISystem
{
    void Update(SDEngine::Scene::SystemContext&) override {}
};
SDENGINE_SYSTEM(TestDummySystem, SDEngine::FrameTiming::Simulation, .after = {"TransformSystem"});

TEST_CASE("a system defined only in the test executable is found by self-registration at the specified position")
{
    const auto schedule = SDEngine::Scene::BuildSchedule(SDEngine::Scene::SystemRegistry::Get().GetSystems());
    REQUIRE(schedule.has_value());
    const auto order = schedule->GetOrder(SDEngine::FrameTiming::Simulation);
    const auto transform = std::ranges::find(order, "TransformSystem");
    const auto dummy = std::ranges::find(order, "TestDummySystem");
    REQUIRE(dummy != order.end());
    CHECK(transform < dummy);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 実行順の CPU テスト | `SystemScheduleTests`、`SystemRunnerTests`（動く時の区別を含む） | doctest の結果（`Build/test-log.txt`） |
| 2. 既存ファイルの変更 0 | `SelfRegistrationTests`（ダミーはテストの exe の中だけ） | doctest の結果 |
| 起動時の順番のログ | `RunTests.bat` の Runtime.exe の起動 | `Build/test-log.txt` の段階ごとの順番の行 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- `Scene.lib` に置いた `TransformSystem` の登録が、Runtime.exe とテストの exe に入るか（静的ライブラリの中の自己登録は、リンクで消えることがある）。入れ方は FR-ECS-05 で決めた `/WHOLEARCHIVE:Scene.lib`。
- FR-TASK-03 で作った「段階を進める処理」の呼び方が、`SystemRunner` の段階の前に置ける形になっているか。

### 先に要るもの

- 親子関係と Transform システム（FR-ECS-02。最初に登録するシステム）
- フレームの段階と時間で待つ（02 の FR-TASK-03。`SDEngine::FrameTiming` の段階と、段階で再開するタスク）。02 が `main` に入るまで、2 つ目の worktree ではこの要件を飛ばす（D-ENV-15）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 編集中（Stopped）にも動くシステムの印: `SystemDesc` に動く時の区別（「常に」/「再生中だけ」）を持たせる。既定は「再生中だけ」で、Transform のシステムと描画データの取り出しのシステムは「常に」（D-ECS-09）。

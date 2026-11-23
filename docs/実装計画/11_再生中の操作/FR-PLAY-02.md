# FR-PLAY-02 キーでのクリップの切り替え

| 項目 | 内容 |
|---|---|
| まとまり | [11 再生中の操作](../11_再生中の操作.md) |
| 仕様書 | [31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) §2）、D-PLAY-01、D-PLAY-03、D-ANIM-04、D-ECS-06、D-ECS-07、D-ECS-09、D-ENG-37、D-ENG-59 (A)、[coding-style](../../rules/coding-style.md) から作った。コンポーネントの登録は「コンポーネントの型情報（Reflection）登録」（FR-ECS-05）の `SDENGINE_COMPONENT`、システムの登録は FR-ECS-03 の `SDENGINE_SYSTEM`、入力は「再生中の入力の受け取り」（FR-PLAY-01）の `PlayInput`、`SystemContext::play_input`、Animator は FR-ANIM-02 の `Animator::current_clip` に合わせた。

### 受け入れ条件（仕様書のまま）

CPU テスト: 入力を注入し、システムを 1 回動かした結果を比べる。

1. Clip Key Input を付けたエンティティの Current Clip が、1 キーで 0、2 キーで 1 になる（テンキーも同じ）。
2. 付けていないエンティティの Animator は変わらない。
3. Clip Key Input を外すと、キーを注入しても変わらない。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/ClipKeyInput.h`、`Scene/EngineComponents.cpp`（足す） | `SDEngine::Scene::ClipKeyInput` | 項目を持たないコンポーネント。`SDENGINE_COMPONENT` で登録し、Inspector の Add Component の一覧に入る（25_Inspector）。Unity に無い型なので、クラス ID は 114（MonoBehaviour に当たる。D-ENG-59 (A)）。カテゴリは `Animation` |
| Scene | `Scene/ClipKeyInputSystem.h/.cpp` | `SDEngine::Scene::ClipKeyInputSystem` | C++ の ECS のシステム（D-PLAY-03）。`SDENGINE_SYSTEM` で、段階は Simulation、前後の指定は `before = "AnimatorSystem"`（D-ECS-07）、動く時の区別は「再生中だけ」（D-ECS-09 の既定）。`ClipKeyInput` と `Animator` を両方持つエンティティだけについて、そのフレームで押されたキー（`PlayInput::WasKeyPressed`）で `current_clip` を書く |
| Scene | `Scene/ClipKeyInputSystem.cpp` | `kClipKeyBindings` | キーと番号の対応の固定の表（`constexpr std::array`）。`'1'` と `VK_NUMPAD1` で 0、`'2'` と `VK_NUMPAD2` で 1（決めたこと 1） |
| テスト | `Tests/Runtime.Tests/Scene/ClipKeyInputSystemTests.cpp` | — | 受け入れ条件 1〜3 |
| テスト | `Tests/Editor.Tests/Inspector/AddComponentTests.cs`（足す） | — | Add Component の一覧に Clip Key Input が出る（型情報からの一覧。FR-INS-04 のテストに 1 件足す） |

- 切り替えそのもの（先頭から再生、範囲の外の扱い）は「再生中のクリップの切り替え」（FR-ANIM-04）が行う。このシステムは番号を書くだけ。
- 毎フレームの処理なので、定常状態でヒープを確保しない（D-ENG-37、NFR-11）。エンティティの走査は `entt` のビュー（`ClipKeyInput` と `Animator` の 2 つ）で行う。

### 手順

1. `ClipKeyInput` を作って登録し、C# の生成物を作り直す。Add Component の一覧のテストに 1 件足す。
2. `ClipKeyInputSystem` の空の実装と、テスト（下の 1〜3）を先に書いて失敗を確かめる。
3. キーの表と書き込みを作り、テストを通す。
4. 起動時の順番のログ（FR-ECS-03 の `BuildSchedule`）で、`ClipKeyInputSystem` が `AnimatorSystem` の前に並ぶことを確かめる。
5. FR-PLAY-01 の UI 自動化のテストを、FR-ANIM-04 とそろってから通す（D-PH-16）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/ClipKeyInputSystemTests.cpp
TEST_CASE("number keys and numpad keys set Current Clip on entities with Clip Key Input")  // 1
{
    ClipKeyFixture fixture;
    auto character = fixture.AddAnimatorEntity(TestGuid(1), /*clip_key_input=*/true);
    for (const auto [key, expected] : {std::pair{'2', 1}, {'1', 0}, {VK_NUMPAD2, 1}, {VK_NUMPAD1, 0}})
    {
        fixture.play_input.Press(key);
        fixture.RunClipKeyInputSystem();
        CHECK(fixture.Animator(character).current_clip == expected);
    }
}

TEST_CASE("entities without Clip Key Input keep their Current Clip")  // 2
{
    ClipKeyFixture fixture;
    fixture.AddAnimatorEntity(TestGuid(1), true);
    auto other = fixture.AddAnimatorEntity(TestGuid(2), false);
    fixture.play_input.Press('2');
    fixture.RunClipKeyInputSystem();
    CHECK(fixture.Animator(other).current_clip == 0);
}

TEST_CASE("removing Clip Key Input stops the switching and moving it switches the other entity")  // 3
{
    // 1 に付けて外す → '2' を押しても 0 のまま。2 に付け替える → 2 だけ 1 になる（31 §1）
}

TEST_CASE("Clip Key Input system runs before the Animator system")
{
    const auto schedule = SDEngine::Scene::BuildSchedule(SDEngine::Scene::SystemRegistry::Get().GetSystems());
    CHECK(IndexOf(*schedule, "ClipKeyInputSystem") < IndexOf(*schedule, "AnimatorSystem"));
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 1 キーで 0、2 キーで 1（テンキーも） | `ClipKeyInputSystemTests`（L1）: `PlayInput` に 4 種類のキー（上の 1、2、テンキーの 1、2）を順に注入し、1 回ずつ動かして Current Clip を確かめる | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行、`Build/test-log.txt` |
| 2. 付けていないエンティティは変わらない | 同じテストで、Animator だけのエンティティを並べて置き、Current Clip が変わらないことを確かめる | 同上 |
| 3. 外すと変わらない | 同じテストで `ClipKeyInput` を外してからキーを注入し、変わらないことを確かめる。別のエンティティに付け替えると、そちらが変わることも確かめる（31 §1） | 同上 |
| （補助）Add Component の一覧 | `AddComponentTests`（L1） | `Build/test-results.txt` の「L1 C# unit tests (xUnit)」の行 |
| （共通）ヒープ確保 | 毎フレームのヒープ確保 0（NFR-11。`Runtime.exe --count-allocations --play`、Release） | `Build/test-results.txt` |

### 先に要るもの

- 再生中の入力の受け取り（FR-PLAY-01）
- 再生中のクリップの切り替え（FR-ANIM-04）
- Animator コンポーネントとボーン更新（FR-ANIM-02）
- コンポーネントの型情報（Reflection）登録（FR-ECS-05）、Add Component（FR-INS-04）

### 実装で確かめること

- 項目を持たないコンポーネントを `entt` に入れたとき、空の型の扱い（`entt` は空の型を記憶を持たないタグとして扱う）で `SDENGINE_COMPONENT` の操作（追加、削除、YAML の書き出し）が通るか。通らなければ、型情報に載せない 1 バイトの埋め草を置く。
- シーンの YAML に、項目の無い MonoBehaviour（クラス ID 114）として書き出し、読み戻せるか（D-ENG-59 (A)）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

なし（確認したいことは無かった。仕様書と決定で足りる）。
- 並びの問題（D-PH-16）: 「再生中のキー入力」（FR-PLAY-01）と FR-PLAY-02 は互いに依存するので、続けて作り、受け入れ条件は 2 つがそろってから一緒に確かめる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

1. 自己解決（D-PH-31）: キーは「押し続け」ではなく、そのフレームで押されたとき（`WasKeyPressed`）だけ番号を書く。対応は `kClipKeyBindings` の固定の表に置き、同じフレームで 1 と 2 が両方押されたら表の後ろ（2）を使う。理由: 押し続けても毎フレーム書き直さず、キーを増やすときは表に 1 行足すだけで済む。
2. 自己解決（D-PH-31）: `ClipKeyInputSystem` は Simulation の段階で `AnimatorSystem` の前（`before`）に置く。Initialization の `PlayInputSystem`（FR-PLAY-01）は段階が前なので、前後の指定は要らない。理由: 同じフレームの入力で、その更新のうちに切り替わる（FR-ANIM-04 の「次の更新で」に合う）。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

3. `--count-allocations --play` の `--play`（起動したら再生の状態にする）は、表でいちばん前にそれを使う「Animator コンポーネントとボーン更新」（FR-ANIM-02。07）で最小の形を作ったものを使う。この要件では足さない（デモ v1（FR-DEMO-01）は、`--frames` を省いたときのフレーム数だけを足す）。理由: ヒープ確保の確認（NFR-11）に要る引数が、表で前の要件でそろう（D-PH-17）。

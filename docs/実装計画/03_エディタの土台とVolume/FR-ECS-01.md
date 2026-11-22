# FR-ECS-01 エンティティとコンポーネントの構造

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2）、§3.1 と §3.3 の決定（D-ECS-01、D-ECS-02、D-ENG-06、U-04）、[02_規約](../../仕様書/基盤/02_規約.md) §3.3 の GUID の表記、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。03 の ECS とエディタの同期は、すべてこの上に作る。

### 受け入れ条件（仕様書のまま）

1. エンティティの作成と削除、コンポーネントの追加と削除の CPU テストが通る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Guid.h/.cpp` | `SDEngine::Guid`、`SDEngine::GuidHash` | 128bit の ID（U-04。アセットの GUID と同じ形式。D-CNV-07）。`Parse(std::string_view)` は `std::optional<Guid>`、`ToString()` はハイフンなし小文字 16 進 32 桁（[02_規約](../../仕様書/基盤/02_規約.md) §3.3）。`operator<=>`。発番はエディタが行う（U-04）ので、ランタイムに乱数の発番は作らない |
| Scene | `Scene/Scene.h/.cpp` | `SDEngine::Scene::Scene` | `entt::registry` を中に持つ薄いラッパ（D-ENG-06）。`CreateEntity(Guid)` は `Result<Entity, SceneError>`、`DestroyEntity(Entity)`、`FindEntity(Guid)` は `std::optional<Entity>`、`GetEntityCount()`。GUID → entity の表を持ち、削除で表から消す |
| Scene | `Scene/Entity.h` | `SDEngine::Scene::Entity` | `entt::entity` と `Scene&` を組にした値。`Add<T>(T value)`、`Remove<T>()`、`Has<T>()`、`Get<T>()`、`GetGuid()`、`IsValid()`。テンプレートは `requires Component<T>` |
| Scene | `Scene/Component.h` | `SDEngine::Scene::Component`（concept）、`EntityGuid` | `Component` は「データだけの構造体」の条件（集成体で、既定の構築とコピーができる）。`EntityGuid` は各エンティティが持つ GUID（entity → GUID の向き） |
| Scene | `Scene/SceneError.h` | `SDEngine::Scene::SceneError` | `enum class`。`DuplicateGuid`、`UnknownEntity`。値の名前は [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（ack）の `rejected` のコードに合わせ、FR-EDT-03 で足していく |

- 生きている GUID の重複した作成は `DuplicateGuid` で断る（21_通信と同期 3.4 節「全体送り直しとアセットの参照管理」）。削除したあとに同じ GUID で作るのは許す（Undo で同じ ID を復元する。U-04）。
- EnTT の型は `Scene/` の外の公開の型（引数と戻り値）に出さない。`Entity` のテンプレートの中だけで使う（自作 ECS に差し替えられるように。D-ENG-06）。
- 呼び出し側がすぐ対処する失敗（重複した GUID）は `Result`、バグ（無効な `Entity` で `Get<T>()` を呼ぶなど）は `SDEngine::Check` で止める。

### 手順

1. Scene の `pch.h` に `<entt/entt.hpp>` を足す（D-ENG-35）。Scene.vcxproj が Core を参照していることを確かめる。今の `Scene.h` / `Scene.cpp` の `LibraryName()` は、`Tests/Runtime.Tests/LibraryNames.cpp` と一緒に、機能が入ったこの時点で消す（コメントのとおり）。
2. `Core/Guid` を作る。テストを先に書く（下の 1）。
3. `Scene`、`Entity`、`EntityGuid` を作り、作成と削除のテストを通す（下の 2）。
4. コンポーネントの追加と削除のテストを通す（下の 3）。テスト用のコンポーネントはテストの中に置く。

### テストコード（`Tests/Runtime.Tests/Core/`、`Tests/Runtime.Tests/Scene/`）

```cpp
// Core/GuidTests.cpp
TEST_CASE("Guid round-trips through the 32 lowercase hex digit form")
{
    constexpr std::string_view TEXT = "0123456789abcdef0123456789abcdef";
    const auto guid = SDEngine::Guid::Parse(TEXT);
    REQUIRE(guid.has_value());
    CHECK(guid->ToString() == TEXT);
    CHECK_FALSE(SDEngine::Guid::Parse("0123456789ABCDEF").has_value());  // 桁が足りない
    CHECK_FALSE(SDEngine::Guid::Parse("01234567-89ab-cdef-0123-456789abcdef").has_value());  // ハイフンは使わない
}

// Scene/SceneEntityTests.cpp（受け入れ条件 1: 作成と削除）
TEST_CASE("an entity is created with its GUID and removed from the table when destroyed")
{
    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = TestGuid(1);
    auto entity = scene.CreateEntity(guid);
    REQUIRE(entity.has_value());
    CHECK(scene.FindEntity(guid).has_value());
    CHECK(entity->GetGuid() == guid);

    scene.DestroyEntity(*entity);
    CHECK_FALSE(scene.FindEntity(guid).has_value());
    CHECK(scene.GetEntityCount() == 0);
}

TEST_CASE("creating a live GUID twice fails, and the GUID can be used again after destroy (undo)")
{
    SDEngine::Scene::Scene scene;
    auto first = scene.CreateEntity(TestGuid(1));
    REQUIRE(first.has_value());
    const auto duplicate = scene.CreateEntity(TestGuid(1));
    REQUIRE_FALSE(duplicate.has_value());
    CHECK(duplicate.error() == SDEngine::Scene::SceneError::DuplicateGuid);

    scene.DestroyEntity(*first);
    CHECK(scene.CreateEntity(TestGuid(1)).has_value());
}

// Scene/SceneComponentTests.cpp（受け入れ条件 1: 追加と削除）
struct TestHealth
{
    int32_t value = 100;
};

TEST_CASE("a component is added, read and removed")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(TestHealth{.value = 5});
    REQUIRE(entity->Has<TestHealth>());
    CHECK(entity->Get<TestHealth>().value == 5);
    entity->Remove<TestHealth>();
    CHECK_FALSE(entity->Has<TestHealth>());
}
```

- `TestGuid(n)` はテストの共通の関数（`Tests/Runtime.Tests/Common/`）で、n から決まった GUID を作る。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 作成と削除、追加と削除の CPU テスト | `SceneEntityTests`、`SceneComponentTests`、`GuidTests` | doctest の結果（`Build/test-log.txt`） |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- EnTT v4.0.0 の API の名前（`create`、`destroy`、`emplace`、`remove`、`all_of`、`get`）と、`entt::entity` の世代（削除したあとの古い値が無効になること）。v3 の資料と違うところがあれば、ラッパの内側だけで合わせる。
- `Entity.h` が EnTT のヘッダを読むことで、Scene を使う側（Runtime.exe、テスト）のビルドの時間がどれだけ延びるか（D-ENG-35、D-ENG-36）。目立てば、テンプレートを使わない窓口（型の名前で触る関数。FR-ECS-05）を主にする。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

なし（確認したいことは無かった）。

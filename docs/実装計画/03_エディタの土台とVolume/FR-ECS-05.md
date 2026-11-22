# FR-ECS-05 コンポーネントの型情報（Reflection）登録

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2）、§3.3 の決定（D-ECS-05、Q-EDT-11、D-ECS-08、「型情報の中身」、D-SCOPE-07）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節「型情報（N-21-07、X-05、X-08、X-18）」、規約から作った。FR-ECS-01 の `Scene` の上に作る。型情報の書き出しと C# の生成（FR-EDT-02）は、この登録を読む。

### 受け入れ条件（仕様書のまま）

1. 型情報の列挙と、JSON への往復の CPU テストが通る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Reflection/TypeInfo.h/.cpp` | `SDEngine::FieldType`、`FieldMeta`、`FieldCondition`、`RefInfo`、`FieldInfo`、`EnumInfo`、`ComponentTypeInfo` | 型情報の中身（20_ECS §3.3「型情報の中身」、21 3.4 節）。`FieldType` は `ftype` の値（notes C §8.2 の形）。`FieldMeta` は min、max、range、tooltip、header、hideInInspector、hdr、showAlpha、unit、step。`FieldCondition` は 1 つのフィールドとの比較と、その and / or（評価はエディタだけ）。`ComponentTypeInfo` は型名、`category`、`runtimeOnly`、`formerNames`、フィールドの並び |
| Core | `Core/Reflection/TypeRegistry.h/.cpp` | `SDEngine::TypeRegistry` | 登録された型情報の表。`RegisterComponent()`、`RegisterEnum()`、`GetComponents()`（型名の順の `std::span<const ComponentTypeInfo>`）、`FindComponent(std::string_view)`。静的初期化から呼ばれるので、関数の中の static で持つ |
| Core | `Core/Reflection/Reflect.h` | `SDENGINE_FIELD`、`SDENGINE_ENUM` | フィールドとメタを 1 か所に書くマクロ。既定値は、C++ のフィールドの初期値（`T{}` の値）から取る |
| Core | `Core/Reflection/FieldJson.h/.cpp` | `SDEngine::FieldToJson()`、`FieldFromJson()` | 1 つのフィールドの値と JSON（nlohmann/json）の変換。`FieldFromJson` は `Result<void, FieldError>`（`UnknownField`、`BadValue`。21 3.4 節の `rejected` のコードと同じ名前）。float は有効桁 9 桁で書く（N-21-01） |
| Scene | `Scene/ComponentRegistration.h` | `SDENGINE_COMPONENT` | コンポーネントを登録するマクロ（D-ECS-05、D-ENV-09）。Core の `TypeRegistry` に型情報を、Scene の `ComponentRegistry` に操作を入れる |
| Scene | `Scene/ComponentRegistry.h/.cpp` | `SDEngine::Scene::ComponentOps`、`ComponentRegistry` | 型の名前でコンポーネントを触る操作（追加、削除、有無、JSON への書き出し、JSON からの設定）。エディタからの命令（FR-EDT-03）と、シーンの読み込み（FR-ECS-06）が使う |

- nlohmann/json は Core の `pch.h` に入れる（D-ENG-35）。Core の公開ヘッダは `nlohmann/json_fwd.hpp` だけを読む。
- 型情報の正は C++ の 1 か所（D-ECS-05、U-14-1）。C# 側のコンポーネントのクラスは作らない（D-ECS-08）。
- JSON のフィールド名は、C++ のメンバ名（`snake_case`）から `SDENGINE_FIELD` が自動で camelCase に変える（`spot_angle` → `spotAngle`。notes C §8.2 の形）。名前は 1 か所に書く（D-ECS-05）。変換は `Core/Reflection/FieldName.h` の `constexpr` の関数 `ToCamelCase()` に置き、テストで確かめる。
- JSON の値の書き方は notes C §2.3 の表に従い、GUID の表記とアセット参照の形だけ 02_規約 に合わせる（D-CNV-09）:

| 値 | JSON |
|---|---|
| float | 有効桁 9 桁（N-21-01） |
| Vector2/3/4、Quaternion（x, y, z, w）、Color（リニア RGBA） | 配列 |
| enum | `SDENGINE_ENUM` に書いた名前の文字列 |
| エンティティ参照 | `{"entity": "<guid>"}`。無参照は `null` |
| アセット参照 | `{"guid": "<guid>", "fileID": 1234}`（`fileID` は 64 bit 整数。02_規約 §3.3、D-CNV-09） |
| GUID | ハイフンなし、小文字の 16 進数 32 桁（D-CNV-09） |

- 静的ライブラリの中の自己登録がリンクで消えないよう、Runtime.exe と Runtime.Tests.exe のリンクに `/WHOLEARCHIVE:Scene.lib` を足す（D-ENV-09 を保ち、登録する側のファイルを触らない）。システムの登録（FR-ECS-03）と Rendering Debugger のパネル（FR-DBG-01）も同じ形で、それぞれのライブラリを足す。

### 手順

1. Core の `pch.h` に `<nlohmann/json.hpp>` を足す。Runtime.vcxproj と Runtime.Tests.vcxproj のリンクの追加オプションに `/WHOLEARCHIVE:Scene.lib` を足す（[libraries](../../rules/libraries.md) の `*.vcxproj` を触るときの決まりに従う）。
2. `TypeInfo`、`TypeRegistry` を作る。テストの中だけで登録したコンポーネントで、列挙のテストを先に書く（下の 1）。
3. `FieldName`（camelCase の変換）と `FieldJson` を作り、名前の変換と型ごとの往復のテストを通す（下の 2）。ベクトル、enum、エンティティ参照、アセット参照は上の表の形で書く。
4. `SDENGINE_COMPONENT` と `ComponentRegistry` を作り、エンティティのコンポーネントを型の名前で JSON に書き出して戻すテストを通す（下の 3）。
5. FR-ECS-01 の `EntityGuid` は `runtimeOnly` として登録する（digest と保存の対象外。21 3.4 節）。

### テストコード（`Tests/Runtime.Tests/Core/`、`Tests/Runtime.Tests/Scene/`）

```cpp
// Scene/TestComponents.cpp（テストの exe の中だけで登録する）
enum class TestMode : int32_t { Off, On };
SDENGINE_ENUM(TestMode, Off, On);

struct TestLamp
{
    TestMode mode = TestMode::On;
    float intensity = 1.5f;
    int32_t count = 3;
    float spot_angle = 30.0f;
};
SDENGINE_COMPONENT(TestLamp, "Test",
    SDENGINE_FIELD(mode),
    SDENGINE_FIELD(intensity, .min = 0.0f, .tooltip = "明るさ", .unit = "lux"),
    SDENGINE_FIELD(count, .visible_if = SDEngine::FieldCondition::Equals("mode", "On")),
    SDENGINE_FIELD(spot_angle));

// Core/TypeRegistryTests.cpp（受け入れ条件 1: 列挙）
TEST_CASE("registered components are enumerated with their fields, defaults and meta")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("TestLamp");
    REQUIRE(info.has_value());
    const SDEngine::ComponentTypeInfo& lamp = info->get();
    CHECK(lamp.category == "Test");
    REQUIRE(lamp.fields.size() == 4);
    CHECK(lamp.fields[3].name == "spotAngle");  // snake_case のメンバ名を camelCase に変える
    CHECK(lamp.fields[1].type == SDEngine::FieldType::Float);
    CHECK(lamp.fields[1].meta.min == 0.0f);
    CHECK(lamp.fields[1].default_value == nlohmann::json(1.5f));
    CHECK(lamp.fields[2].visible_if.has_value());
}

// Scene/ComponentJsonTests.cpp（受け入れ条件 1: JSON への往復）
TEST_CASE("a component round-trips through JSON by its type name")
{
    SDEngine::Scene::Scene scene;
    auto entity = scene.CreateEntity(TestGuid(1));
    REQUIRE(entity.has_value());
    entity->Add(TestLamp{.mode = TestMode::Off, .intensity = 0.1f, .count = 7});

    const auto& ops = SDEngine::Scene::ComponentRegistry::Get().Find("TestLamp")->get();
    const nlohmann::json written = ops.ToJson(*entity);
    entity->Remove<TestLamp>();
    REQUIRE(ops.AddFromJson(*entity, written).has_value());
    CHECK(entity->Get<TestLamp>().intensity == 0.1f);  // 9 桁で書けば float はビットまで戻る
    CHECK(entity->Get<TestLamp>().mode == TestMode::Off);
    CHECK(written["mode"] == "Off");  // enum は名前の文字列
    CHECK(written.contains("spotAngle"));
}

// Core/FieldJsonTests.cpp（値の書き方）
TEST_CASE("vectors are arrays, asset references are guid and fileID, and empty entity references are null")
{
    // Vector3{1, 2, 3} → [1.0, 2.0, 3.0]
    // AssetRef{TestGuid(2), 1234} → {"guid": "<32 桁>", "fileID": 1234}（ハイフンなし小文字。D-CNV-09）
    // 無参照の EntityRef → null、参照あり → {"entity": "<32 桁>"}
    // それぞれ FieldFromJson で戻して一致することを確かめる
}

TEST_CASE("a value of the wrong type is rejected as BadValue")
{
    // intensity に文字列を入れた JSON を読ませ、FieldError::BadValue が返ることを確かめる
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 列挙のテストは、エンジンのコンポーネントが増えても壊れないよう、テスト用の型だけを名前で引いて確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 型情報の列挙 | `TypeRegistryTests` | doctest の結果（`Build/test-log.txt`） |
| 1. JSON への往復 | `ComponentJsonTests`、`FieldJsonTests`（`FieldType` の値ごとの往復、値の書き方、camelCase の名前） | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- nlohmann/json で float を有効桁 9 桁で書く方法（N-21-01）。`std::format("{:.9g}")` の文字列から double に戻して入れる案で進め、9 桁を超える桁が出ないことをテストで確かめる。
- マクロの引数の書き方（指示付き初期化の `.min = ...` を可変長引数で受ける形）が、MSVC の `/permissive-` と `/W4` で警告なく通るか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- JSON のフィールド名: C++ のメンバ名（`snake_case`）から、マクロが自動で camelCase に変える。変換の結果はテストで確かめる。
- JSON の値の書き方: notes C §2.3 の表に従う（ベクトル・クォータニオン・色は配列、enum は名前の文字列、エンティティ参照は `{"entity": "<guid>"}`）。GUID の表記とアセット参照の形（`{"guid", "fileID"}`）は 02_規約 に合わせる（D-CNV-09）。
- 自己登録がリンクで消えないよう、Runtime.exe と Runtime.Tests.exe のリンクに `/WHOLEARCHIVE:Scene.lib` を足す。FR-ECS-03 と FR-DBG-01 も同じ形にする。

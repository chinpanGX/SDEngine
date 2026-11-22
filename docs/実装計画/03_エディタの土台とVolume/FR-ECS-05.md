# FR-ECS-05 コンポーネントの型情報（Reflection）登録

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2）、§3.3 の決定（D-ECS-05、Q-EDT-11、D-ECS-08、「型情報の中身」、D-SCOPE-07）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節「型情報（N-21-07、X-05、X-08、X-18）」、決定記録（D-ENG-59。クラス ID と項目の名前。D-ENG-61。YAML の値の書き方と型情報のフィールド名）、規約から作った。FR-ECS-01 の `Scene` の上に作る。型情報の書き出しと C# の生成（FR-EDT-02）は、この登録を読む。

### 受け入れ条件（仕様書のまま）

1. 型情報の列挙と、シーンのファイルの形（Unity と同じ YAML。D-ENG-59）への往復の CPU テストが通る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Reflection/TypeInfo.h/.cpp` | `SDEngine::FieldType`、`FieldMeta`、`FieldCondition`、`RefInfo`、`FieldInfo`、`EnumInfo`、`ComponentTypeInfo` | 型情報の中身（20_ECS §3.3「型情報の中身」、21 3.4 節）。`FieldType` は `ftype` の値（notes C §8.2 の形）。`FieldMeta` は min、max、range、tooltip、header、hideInInspector、hdr、showAlpha、unit、step。`FieldCondition` は 1 つのフィールドとの比較と、その and / or（評価はエディタだけ）。`ComponentTypeInfo` は型名、`category`、`runtimeOnly`、`formerNames`、クラス ID（`class_id`。D-ENG-59 (A)）、現行の版（`serialized_version`。1 から始まる整数。D-ENG-59 (E)）、フィールドの並び |
| Core | `Core/Reflection/TypeRegistry.h/.cpp` | `SDEngine::TypeRegistry` | 登録された型情報の表。`RegisterComponent()`、`RegisterEnum()`、`GetComponents()`（型名の順の `std::span<const ComponentTypeInfo>`）、`FindComponent(std::string_view)`。静的初期化から呼ばれるので、関数の中の static で持つ |
| Core | `Core/Reflection/Reflect.h` | `SDENGINE_FIELD`、`SDENGINE_ENUM` | フィールドとメタを 1 か所に書くマクロ。既定値は、C++ のフィールドの初期値（`T{}` の値）から取る |
| Core | `Core/Reflection/FieldJson.h/.cpp` | `SDEngine::FieldToJson()`、`FieldFromJson()` | 1 つのフィールドの値と JSON（nlohmann/json）の変換。`FieldFromJson` は `Result<void, FieldError>`（`UnknownField`、`BadValue`。21 3.4 節の `rejected` のコードと同じ名前）。float は有効桁 9 桁で書く（N-21-01） |
| Core | `Core/Reflection/ClassId.h` | `SDEngine::ClassId` | クラス ID の定数。Unity にある型は Unity の番号（GameObject 1、Transform 4、Camera 20、MeshRenderer 23、Light 108、Material 21 など）、Unity に無い型は `Script` = 114（D-ENG-59 (A)。114 のドキュメントの最上位の鍵は `MonoBehaviour:`。D-ENG-61 (3)）。シーンの RenderSettings は 104（D-ENG-61 (6)） |
| Scene | `Scene/ComponentRegistration.h` | `SDENGINE_COMPONENT` | コンポーネントを登録するマクロ（D-ECS-05、D-ENV-09）。Core の `TypeRegistry` に型情報を、Scene の `ComponentRegistry` に操作を入れる。クラス ID を型ごとに渡す（D-ENG-59 (A)） |
| Scene | `Scene/ComponentRegistry.h/.cpp` | `SDEngine::Scene::ComponentOps`、`ComponentRegistry` | 型の名前でコンポーネントを触る操作（追加、削除、有無、JSON への書き出し、JSON からの設定）。エディタからの命令（FR-EDT-03）が使う。シーンのファイル（YAML）の読み書き（FR-ECS-06）は、この操作の上に足す |

- JSON（nlohmann/json）は、メッセージと型情報（`schema.json`）の値の形として残る（D-ENG-59 (E)）。シーンと Profile のファイルは YAML で、値の書き方は下の「YAML の値の書き方」（D-ENG-61 (1)）。YAML の読み書きは FR-ECS-06 と FR-VOL-02 で作る。
- nlohmann/json は Core の `pch.h` に入れる（D-ENG-35）。Core の公開ヘッダは `nlohmann/json_fwd.hpp` だけを読む。
- 型情報の正は C++ の 1 か所（D-ECS-05、U-14-1）。C# 側のコンポーネントのクラスは作らない（D-ECS-08）。
- JSON のフィールド名は、C++ のメンバ名（`snake_case`）から `SDENGINE_FIELD` が自動で camelCase に変える（`spot_angle` → `spotAngle`。notes C §8.2 の形）。名前は 1 か所に書く（D-ECS-05）。
- 型情報のフィールド名は、Unity のシリアライズ名から `m_` を除いた名前にする（D-ENG-61 (7)。Transform は `localPosition`、`localRotation`、`localScale`）。C++ のメンバ名は、camelCase に変えたときにこの名前になるものを選ぶ（`local_position` → `localPosition`）。Unity に無い型は、型情報の名前をそのまま使う。UI テストの AutomationId も型情報の名前を使う（D-ENG-61 (7)）。変換は `Core/Reflection/FieldName.h` の `constexpr` の関数 `ToCamelCase()` に置き、テストで確かめる。
- YAML のファイル（シーン、Profile）の項目の名前は、型情報の名前に `m_` を付け、先頭を大文字にしたもの（`spotAngle` → `m_SpotAngle`。D-ENG-59 (C)）。変換の表は手で持たず、同じ `FieldName.h` の `ToYamlName()` で作る。
- JSON の値の書き方は notes C §2.3 の表に従い、GUID の表記とアセット参照の形だけ 02_規約 に合わせる（D-CNV-09）:

| 値 | JSON |
|---|---|
| float | 有効桁 9 桁（N-21-01） |
| Vector2/3/4、Quaternion（x, y, z, w）、Color（リニア RGBA） | 配列 |
| enum | `SDENGINE_ENUM` に書いた名前の文字列 |
| エンティティ参照 | `{"entity": "<guid>"}`。無参照は `null` |
| アセット参照 | `{"guid": "<guid>", "fileID": 1234}`（`fileID` は 64 bit 整数。02_規約 §3.3、D-CNV-09） |
| GUID | ハイフンなし、小文字の 16 進数 32 桁（D-CNV-09） |

- YAML の値の書き方（D-ENG-61 (1)。Unity と同じ。シーンと Profile のファイル、全体送りと `SyncDoc` の中身）:

| 値 | YAML |
|---|---|
| bool | 0 / 1 |
| enum | 整数（列挙子の値）。値は宣言の順に 0 から振り、C++ で明示する。振り直さず、足すときは後ろに足す（D-ENG-62 (1)） |
| Vector2/3/4、Quaternion | `{x: , y: }`、`{x: , y: , z: }`、`{x: , y: , z: , w: }` |
| Color（リニア RGBA） | `{r: , g: , b: , a: }` |
| アセット参照 | `{fileID: <ID>, guid: <GUID>, type: <2 か 3>}`。`type` は 2 が本体が YAML のアセット、3 がインポートしたアセット（D-ENG-61 (4)） |
| fileID | 符号付きの 64 bit 整数（D-ENG-61 (5)） |
| float | 読み戻すと同じ値になる最短の 10 進表記（C++ は `std::to_chars`、C# は `"R"`。D-ENG-62 (5)） |
| エンティティ参照 | GameObject の fileID の `{fileID: <ID>}`。無参照は `{fileID: 0}`（D-ENG-62 (4)） |

- 静的ライブラリの中の自己登録がリンクで消えないよう、Runtime.exe と Runtime.Tests.exe のリンクに `/WHOLEARCHIVE:Scene.lib` を足す（D-ENV-09 を保ち、登録する側のファイルを触らない）。システムの登録（FR-ECS-03）と Rendering Debugger のパネル（FR-DBG-01）も同じ形で、それぞれのライブラリを足す。

### 手順

1. Core の `pch.h` に `<nlohmann/json.hpp>` を足す。Runtime.vcxproj と Runtime.Tests.vcxproj のリンクの追加オプションに `/WHOLEARCHIVE:Scene.lib` を足す（[libraries](../../rules/libraries.md) の `*.vcxproj` を触るときの決まりに従う）。
2. `TypeInfo`、`TypeRegistry` を作る。テストの中だけで登録したコンポーネントで、列挙のテストを先に書く（下の 1）。
3. `FieldName`（camelCase の変換と、YAML の名前の `ToYamlName()`）と `FieldJson` を作り、名前の変換と型ごとの往復のテストを通す（下の 2）。ベクトル、enum、エンティティ参照、アセット参照は上の表の形で書く。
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
SDENGINE_COMPONENT(TestLamp, "Test", SDEngine::ClassId::Script,   // Unity に無い型は 114（D-ENG-59 (A)）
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
    CHECK(lamp.class_id == 114);
    CHECK(lamp.serialized_version == 1);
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

// Core/FieldNameTests.cpp（YAML の名前。D-ENG-59 (C)）
TEST_CASE("the YAML name is m_ and the field name with its first letter in upper case")
{
    CHECK(SDEngine::ToYamlName("spotAngle") == "m_SpotAngle");
    CHECK(SDEngine::ToYamlName("localPosition") == "m_LocalPosition");
    CHECK(SDEngine::ToCamelCase("local_position") == "localPosition");  // 型情報の名前は Unity のシリアライズ名から m_ を除いたもの（D-ENG-61 (7)）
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
| 1. 型情報の列挙 | `TypeRegistryTests`（クラス ID と版を含む） | doctest の結果（`Build/test-log.txt`） |
| 1. JSON への往復 | `ComponentJsonTests`、`FieldJsonTests`（`FieldType` の値ごとの往復、値の書き方、camelCase の名前）、`FieldNameTests`（YAML の名前） | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- nlohmann/json で float を有効桁 9 桁で書く方法（N-21-01）。`std::format("{:.9g}")` の文字列から double に戻して入れる案で進め、9 桁を超える桁が出ないことをテストで確かめる。
- マクロの引数の書き方（指示付き初期化の `.min = ...` を可変長引数で受ける形）が、MSVC の `/permissive-` と `/W4` で警告なく通るか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- JSON のフィールド名: C++ のメンバ名（`snake_case`）から、マクロが自動で camelCase に変える。変換の結果はテストで確かめる。
- JSON の値の書き方: notes C §2.3 の表に従う（ベクトル・クォータニオン・色は配列、enum は名前の文字列、エンティティ参照は `{"entity": "<guid>"}`）。GUID の表記とアセット参照の形（`{"guid", "fileID"}`）は 02_規約 に合わせる（D-CNV-09）。
- 自己登録がリンクで消えないよう、Runtime.exe と Runtime.Tests.exe のリンクに `/WHOLEARCHIVE:Scene.lib` を足す。FR-ECS-03 と FR-DBG-01 も同じ形にする。

### 決めたこと（2026-11-22。D-ENG-61）

- YAML の値の書き方は Unity と同じ（bool は 0 / 1、enum は整数、ベクトルは `{x, y, z}`、色は `{r, g, b, a}`。上の表）。JSON（メッセージと型情報）の書き方は変えない。
- 型情報のフィールド名は、Unity のシリアライズ名から `m_` を除いた名前（Transform は `localPosition` など）。114 の最上位の鍵は `MonoBehaviour:`。
- enum の値は宣言の順に 0 から振って明示し、振り直さない。YAML の float は最短の 10 進表記、エンティティ参照は GameObject の fileID（D-ENG-62）。

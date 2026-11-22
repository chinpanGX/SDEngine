# FR-ECS-06 エディタ側のデータ保持

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2）、§3.3 の決定（U-04、D-EDT-03、D-ECS-08、「手書きの窓口」）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節「型情報（N-21-07、X-05、X-08、X-18）」、[02_規約](../../仕様書/基盤/02_規約.md) §3.3、[csharp-editor](../../rules/csharp-editor.md)、規約から作った。C# は FR-EDT-02 の `SchemaDocument`、C++ は FR-ECS-05 の `ComponentRegistry` と FR-ECS-02 の親子の上に作る。

### 受け入れ条件（仕様書のまま）

1. C# のデータを JSON に保存し、ランタイムが読んで同じワールドになる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Data/EntityId.cs` | `EntityId` | エディタが発番する 128bit の GUID（U-04）。表記はハイフンなし小文字 16 進 32 桁（02_規約 §3.3）。`NewId()` は `Guid.NewGuid()` から作る |
| Editor.Core | `Data/ComponentData.cs` | `ComponentData` | 汎用の入れ物: 型の名前と、項目名から値（`JsonNode`）への表（D-ECS-08）。`CreateDefault(schema, typeName)` は型情報の既定値で埋める。`Validate(schema)` は型情報で検証する。コンポーネントごとの C# のクラスは作らない |
| Editor.Core | `Data/TransformView.cs`、`Data/EntityInfoView.cs` | `TransformView`、`EntityInfoView` | 手書きの型付きの窓口は、この 2 つだけ（Transform と EntityInfo。20_ECS §3.3）。中身は `ComponentData` を読み書きする |
| Editor.Core | `Data/EntityData.cs`、`Data/SceneDocument.cs` | `EntityData`、`SceneDocument` | エンティティ（ID、親、兄弟の順、コンポーネントの並び）とシーン（根の並び）。編集用の正のデータ（D-EDT-03） |
| Editor.Core | `Data/SceneJson.cs` | `SceneJson.Write()`、`SceneJson.Read()` | シーン JSON の読み書き。`schemaVersion` を持つ（U-11 方針 3）。すべてのフィールドを明示して書く（X-18）。無くなったフィールドと未知のコンポーネントは保持して書き戻す（21 3.4 節） |
| Scene | `Scene/EntityInfo.h` | `SDEngine::Scene::EntityInfo` | 名前、有効、Tag、Layer、Static（20_ECS §3.3「手書きの窓口」）。`SDENGINE_COMPONENT` で登録する |
| Scene | `Scene/SceneLoader.h/.cpp` | `SDEngine::Scene::LoadSceneJson()`、`SceneLoadError` | シーン JSON から `Scene` を作る。親が子より先になる順に作る。現行の `schemaVersion` だけを読み、古い版はエラー（X-05）。`Result<void, SceneLoadError>`（何行目のどのエンティティかを持つ） |
| Scene | `Scene/SceneWriter.h/.cpp` | `SDEngine::Scene::WriteSceneJson()` | ワールドをシーン JSON の形に書く。ランタイムはシーンのファイルを書かない（D-EDT-03）ので、比べるためだけに使う（テストと、`DumpWorld`） |

- 例外は、シーンの読み込みの入口（アセットの読み込みの入口と同じ扱い）で捕まえて `Result` に変える（D-ENG-24、D-ENG-41）。
- `EntityInfo` の Static は C++ の予約語なので、メンバ名は `is_static` にする（型情報の名前は、FR-ECS-05 で決めた自動の camelCase で `isStatic`）。
- シーン JSON は、次の最小の形をここで作り、シーンの保存と読み込み（FR-EDT-09）はこれを広げる:

```json
{
  "schemaVersion": 1,
  "entities": [
    {
      "id": "0123456789abcdef0123456789abcdef",
      "parent": null,
      "components": { "EntityInfo": { "name": "Root", "isStatic": false }, "Transform": { "position": [0.0, 0.0, 0.0] } }
    }
  ]
}
```

- `entities` の配列の順は「親が先、兄弟は並び順」。`id` と `parent` は GUID（ハイフンなし、小文字の 16 進数 32 桁。D-CNV-09）で、根の `parent` は `null`。`components` は型名からフィールドの表。値の書き方は FR-ECS-05 の表のとおり。`Parent` と `Children` は `components` に書かない（FR-ECS-02）。
- この形のファイルを、テストシーン（`Tests/Scenes/<名前>.json`。D-TST-09）と、Editor.exe の `--test-scene <JSON>`（D-EDT-16）が使う。

### 手順

1. C# の `EntityId`、`ComponentData`、`EntityData`、`SceneDocument` を作る。型情報で既定値を埋め、検証するテストを先に書く（下の 2）。
2. `TransformView`、`EntityInfoView` を作る。
3. `SceneJson` を作り、見本のシーン（親子 3 段、Transform と EntityInfo とテスト用のコンポーネント）を書き、置いてある期待値のファイル（`Tests/Scenes/ecs06_three_levels.json`）と一致するテストを書く（下の 3）。
4. C++ の `EntityInfo`、`LoadSceneJson`、`WriteSceneJson` を作る。同じ期待値のファイルを読み、ワールドを書き直した JSON が元と同じになるテストを書く（下の 1。受け入れ条件 1）。
5. 古い `schemaVersion` を読むとエラーになるテストを足す。

### テストコード

```csharp
// Tests/Editor.Tests/Data/SceneJsonTests.cs（受け入れ条件 1 の前半: C# のデータを JSON に保存する）
[Fact]
public void SampleScene_IsWrittenToTheCommittedSceneJson()
{
    var schema = SchemaDocument.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));   // リポジトリの schema.json（D-ENG-52）
    var scene = SampleScenes.ThreeLevelHierarchy(schema);              // ID は固定の値
    var json = SceneJson.Write(scene, schema);
    Assert.Equal(RepoFile.Read("Tests/Scenes/ecs06_three_levels.json"), json);   // D-TST-09
}

[Fact]
public void ComponentData_IsFilledWithSchemaDefaults_AndRejectsUnknownFieldTypes() { /* 既定値と検証 */ }

[Fact]
public void UnknownComponent_IsKeptAndWrittenBack() { /* 読んで書くと未知のコンポーネントが残る */ }
```

```cpp
// Tests/Runtime.Tests/Scene/SceneLoaderTests.cpp（受け入れ条件 1 の後半: ランタイムが読んで同じワールドになる）
TEST_CASE("the scene JSON written by the editor builds the same world in the runtime")
{
    const std::string text = ReadTextFile(std::filesystem::path(SDENGINE_TESTS_DIR) / "Scenes" / "ecs06_three_levels.json");  // D-TST-09、D-ENG-57
    SDEngine::Scene::Scene scene;
    REQUIRE(SDEngine::Scene::LoadSceneJson(scene, text).has_value());

    CHECK(scene.GetEntityCount() == 3);
    CHECK(ChildGuids(scene, *scene.FindEntity(TestGuidFromText("..."))).size() == 1);
    // 「同じワールド」は、ワールドを書き直した JSON が元の JSON と同じこと（エンティティ、親、兄弟の順、全フィールドの値）で比べる
    CHECK(nlohmann::json::parse(SDEngine::Scene::WriteSceneJson(scene)) == nlohmann::json::parse(text));
}

TEST_CASE("a scene JSON with an old schemaVersion is an error in the runtime")
{
    // schemaVersion を 1 つ古くした JSON は SceneLoadError になる（移行はエディタだけ。X-05）
}
```

- C# と C++ が同じファイル（`Tests/Scenes/ecs06_three_levels.json`。D-TST-09）を通して結ばれる: C# は「このファイルを書く」、C++ は「このファイルから同じワールドを作る」。
- digest（シーン全体送信と差分同期 FR-EDT-14）ができたら、このテストに digest の一致の確認も足す（FR-EDT-14 の作業で行う）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. C# のデータを JSON に保存 | `SceneJsonTests` | xUnit の結果（`Build/test-log.txt`） |
| 1. ランタイムが読んで同じワールド | `SceneLoaderTests`（C# が書くのと同じファイルを読み、書き直した JSON の一致で比べる） | doctest の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- C# の `JsonNode` に入れた float を書くとき、有効桁 9 桁（N-21-01）で書けるか（`System.Text.Json` の既定は最短表現）。書けなければ、`ComponentData` の数の書き出しに専用の変換を足す。
- C# の書く JSON と C++ の書き直した JSON の比較は、キーの順に依存しない比べ方（`nlohmann::json` の等しさ）で足りるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- シーン JSON の形: `{"schemaVersion": 1, "entities": [{"id", "parent", "components": {型名: {フィールド: 値}}}]}` で、配列の順を「親が先、兄弟は並び順」にする最小の形をここで作り、FR-EDT-09 はこれを広げる。GUID の表記は D-CNV-09、置き場所は `Tests/Scenes/`（D-TST-09）。
- 「同じワールド」の比べ方: C++ がワールドを書き直した JSON と元の JSON の一致で比べる。digest（FR-EDT-14）ができたら、digest の一致も足す。

# FR-EDT-02 型情報の書き出しと Inspector 生成

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.3 節の U-14、3.4 節「型情報（N-21-07、X-05、X-08、X-18）」、[20_ECS](../../仕様書/基盤/20_ECS.md) §3.3（D-ECS-05、D-ECS-08、「型情報の中身」）、[csharp-editor](../../rules/csharp-editor.md)、規約から作った。FR-ECS-05 の `TypeRegistry` の上に作る。C# 側の生成の仕組みは、プロセス分離（FR-EDT-01）より先に要る（U-14-1）。

### 受け入れ条件（仕様書のまま）

1. Reflection の列挙の CPU テスト。
2. 型情報から Inspector の ViewModel を作る C# テスト（条件付き表示、参照の種類、Volume の `override` を含む）。
3. C++ のフィールドの初期値と型情報の既定値が、全コンポーネントで一致する（L1）。
4. リポジトリに置いた `protocol.json` と `schema.json` が、`Runtime.exe --emit-protocol` の今の出力と一致する（C++ の L1）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Reflection/SchemaWriter.h/.cpp` | `SDEngine::WriteSchemaJson()` | `TypeRegistry` から `schema.json` の文字列を作る。項目は 21 3.4 節の型情報（`ftype`、既定値、`category`、`meta`、参照の種類、`visibleIf` / `enabledIf`、`formerNames`）。`runtimeOnly` の型は出さない。キーの順を決めて書き、同じ登録なら毎回同じバイト列にする |
| Core | `Core/Reflection/MessageRegistry.h/.cpp`、`Reflect.h`（足す） | `SDEngine::MessageRegistry`、`SDENGINE_MESSAGE` | メッセージの型を登録するマクロと表（U-14。メッセージの一覧の正は C++ の登録。N-21-01）。フィールドの書き方はコンポーネントと同じ。実際のメッセージは FR-EDT-01 から足す。置き場所は「確認したいこと」の 1 |
| Core | `Core/Reflection/ProtocolWriter.h/.cpp` | `SDEngine::WriteProtocolJson()` | `MessageRegistry` から `protocol.json` を作る（メッセージ、`kind`、本文のフィールド、使う enum） |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | `--emit-protocol <dir>` | 2 つのファイルを書いて終わる。D3D12 もウィンドウも作らない。ビルドの後工程で呼ぶ（X-08） |
| 生成ツール | 置き場所は「確認したいこと」の 1 | `ProtocolGen`（C# のコンソール） | `protocol.json` から、メッセージの C# の型（`System.Text.Json` で読み書きする record）を書く。生成物はリポジトリに置き、手で直さない（X-08） |
| Editor.Core | `Schema/SchemaDocument.cs` | `SchemaDocument`、`ComponentSchema`、`FieldSchema`、`FieldCondition` | `schema.json` を読む。エディタはランタイムが止まっていても、このファイルで編集を続ける（Q-EDT-11） |
| Editor.Core | `Inspector/InspectorViewModelBuilder.cs` | `InspectorViewModelBuilder`、`ComponentInspectorViewModel`、`FieldViewModel` | 型情報とコンポーネントの値（D-ECS-08 の汎用の入れ物）から、フィールドの行の ViewModel を作る。`visibleIf` / `enabledIf` をエディタで評価する。参照の種類（アセットの種類、エンティティ）を行に持たせる。Volume のフィールド（`{"override", "value"}`。D-VOL-07）は、override のチェックと値の 2 つを 1 行に持つ |

- ViewModel は `Editor.Core` に置き、WPF に依存しない（[csharp-editor](../../rules/csharp-editor.md)）。画面に並べる部品は、型情報からの自動表示（FR-INS-03）で作る。
- 生成物があるので、`Editor.Core` は `dotnet build` だけでも通る（X-08）。

### 手順

1. `SchemaWriter` を作り、テスト用のコンポーネント（FR-ECS-05 の `TestLamp`）で中身のテストを書く（下の 1）。
2. 既定値の一致のテストを書く（下の 2）。登録された全コンポーネントで、`T{}` を JSON にした値と `schema.json` の既定値を比べる。
3. `MessageRegistry`、`ProtocolWriter` と、Runtime.exe の `--emit-protocol` を作る。Runtime.vcxproj のビルドの後工程で `--emit-protocol` を呼び、リポジトリの置き場所に書く（置き場所は「確認したいこと」の 1）。
4. 一致のテストを書く（下の 3）。`ChildProcess`（`Tests/Runtime.Tests/Common/`）で `Runtime.exe --emit-protocol <一時フォルダ>` を実行し、リポジトリの 2 つのファイルとバイト列で比べる。
5. `ProtocolGen` を作り、見本の `protocol.json` から生成した結果を、置いてある期待値と比べるテストを書く（下の 5）。
6. `SchemaDocument`、`InspectorViewModelBuilder` を作り、C# のテストを通す（下の 4）。

### テストコード

```cpp
// Tests/Runtime.Tests/Core/SchemaWriterTests.cpp（受け入れ条件 1、3）
TEST_CASE("schema.json lists the test component with its meta and condition")
{
    const auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    const auto lamp = FindComponentByType(schema, "TestLamp");
    REQUIRE(lamp.has_value());
    CHECK((*lamp)["category"] == "Test");
    CHECK(FieldByName(*lamp, "intensity")["meta"]["unit"] == "lux");
    CHECK(FieldByName(*lamp, "count").contains("visibleIf"));
}

TEST_CASE("the default value in the schema equals the C++ initializer for every component")
{
    for (const SDEngine::ComponentTypeInfo& component : SDEngine::TypeRegistry::Get().GetComponents())
    {
        const nlohmann::json constructed = component.default_object_to_json();  // T{} を JSON にしたもの
        for (const SDEngine::FieldInfo& field : component.fields)
        {
            CAPTURE(component.type_name);
            CAPTURE(field.name);
            CHECK(constructed[field.name] == field.default_value);
        }
    }
}

// Tests/Runtime.Tests/Runtime/EmitProtocolTests.cpp（受け入れ条件 4）
TEST_CASE("the committed protocol.json and schema.json equal the current --emit-protocol output")
{
    const auto output_dir = MakeTemporaryDirectory();
    const auto result = RunChildProcess(RuntimeExePath(), {"--emit-protocol", output_dir.string()});
    REQUIRE(result.exit_code == 0);
    CHECK(ReadAllBytes(output_dir / "protocol.json") == ReadAllBytes(CommittedProtocolJsonPath()));
    CHECK(ReadAllBytes(output_dir / "schema.json") == ReadAllBytes(CommittedSchemaJsonPath()));
}
```

```csharp
// Tests/Editor.Tests/Inspector/InspectorViewModelBuilderTests.cs（受け入れ条件 2。見本の schema.json を使う）
[Fact]
public void VisibleIf_HidesFieldUntilConditionHolds()
{
    var schema = SchemaDocument.Parse(TestData.Read("schema_inspector_sample.json"));
    var component = ComponentData.CreateDefault(schema, "SampleLight");   // type = Directional
    var inspector = InspectorViewModelBuilder.Build(schema, component);
    Assert.False(inspector.Field("spotAngle").IsVisible);
    inspector.Field("type").SetValue("Spot");
    Assert.True(inspector.Field("spotAngle").IsVisible);
}

[Fact]
public void ReferenceField_CarriesAssetTypeOrEntityKind() { /* cookie は Texture、target は entity */ }

[Fact]
public void VolumeField_ExposesOverrideAndValue() { /* {"override": false, "value": 1.0} が 1 行の 2 つの値になる */ }

[Fact]
public void EnabledIf_WithAnd_IsEvaluatedByEditor() { /* and / or の組み合わせ */ }
```

- C# の見本の `schema.json` は、Volume のフィールドと参照を含む形で手で書く（Volume の実体は FR-VOL-01 で作るため、C++ にはまだ無い）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 列挙の CPU テスト | `TypeRegistryTests`（FR-ECS-05）、`SchemaWriterTests` | doctest の結果（`Build/test-log.txt`） |
| 2. Inspector の ViewModel の C# テスト | `InspectorViewModelBuilderTests` | xUnit の結果（`Build/test-log.txt`） |
| 3. 既定値の一致（全コンポーネント） | `SchemaWriterTests` の 2 つ目 | doctest の結果 |
| 4. リポジトリのファイル = 今の出力 | `EmitProtocolTests` | doctest の結果 |
| （規約）警告 0 | `RunTests.bat` の L0（C++ の警告、C# の `TreatWarningsAsErrors`） | `Build/test-results.txt` |

### 実装で確かめること

- Runtime.vcxproj の後工程から C# の生成ツールを呼ぶと、`dotnet` の起動の分だけビルドが遅くなる。遅ければ、`protocol.json` が変わったときだけ生成する。
- `--emit-protocol` の出力が、Debug と Release で同じバイト列になるか（登録の順に依存しないよう、型名の順に並べる）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **ファイルの置き場所**（[project-structure](../../project-structure.md) に無い。§8 は「通信の層は Runtime.exe の中と Editor.Core」を今の案としている）。おすすめ: C++ のメッセージの登録は `Runtime/Core/Reflection/`（テストの exe からリンクできるよう、ライブラリに置く）。`protocol.json` と `schema.json` は `Editor/Editor.Core/Protocol/`、生成した C# は `Editor/Editor.Core/Protocol/Generated/`、生成ツールは `Tools/ProtocolGen/`（C# のコンソール。`SDEngine.slnx` に足す）。エディタが起動時に読む `schema.json` は、ビルドで `Build/bin/<構成>/` にコピーする。
2. **`schemaHash` と `protocolHash` の求め方。** 仕様書は「型情報のハッシュ」とだけ書く。おすすめ: キーの順を決めた JSON のバイト列の hash64（digest と同じ関数。FR-EDT-14、X-17）を C++ だけで計算し、ファイルに書く。C# は書かれた値を読む。そうすると hash64 を、FR-EDT-14 より先のこの要件で作ることになる。
3. **型情報からの自動表示（FR-INS-03）との分け目。** おすすめ: この要件は、行の ViewModel（表示するか、使えるか、参照の種類、override）までを作る。WPF の部品と Inspector の画面は FR-INS-03 で作る。

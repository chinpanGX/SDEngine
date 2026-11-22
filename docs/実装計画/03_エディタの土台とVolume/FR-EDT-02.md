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
| Core | `Core/Reflection/SchemaWriter.h/.cpp` | `SDEngine::WriteSchemaJson()` | `TypeRegistry` から `schema.json` の文字列を作る。項目は 21 3.4 節の型情報（`ftype`、既定値、`category`、`meta`、参照の種類、`visibleIf` / `enabledIf`、`formerNames`）。`runtimeOnly` の型は出さない。キーの順を決めて書き、同じ登録なら毎回同じバイト列にする。先頭に `schemaHash` を書く（下の `Hash64`） |
| Core | `Core/Hash64.h/.cpp` | `SDEngine::Hash64()`、`Mix64()` | 自前の hash64 と mix64（splitmix64 の終端）（21 3.4 節「digest」、N-21-03、X-17）。hash64 は FNV-1a 64 を 1 バイトずつ回し、最後に mix64 を掛ける（FR-EDT-14 の決めたことの 1 と同じ定義）。`Mix64` も外から呼べるように公開する。digest（FR-EDT-14）より先に、型情報のハッシュのためにここで作る |
| EditorLink | `Runtime/EditorLink/Protocol/MessageRegistry.h/.cpp` | `SDEngine::EditorLink::MessageRegistry`、`SDENGINE_MESSAGE` | メッセージの型を登録するマクロと表（U-14。メッセージの一覧の正は C++ の登録。N-21-01）。フィールドの書き方はコンポーネントと同じ（Core の `FieldInfo` を使う）。実際のメッセージは FR-EDT-01 から足す。通信のコードは EditorLink に置く（D-ENG-52） |
| EditorLink | `Runtime/EditorLink/Protocol/ProtocolWriter.h/.cpp` | `SDEngine::EditorLink::WriteProtocolJson()` | `MessageRegistry` から `protocol.json` を作る（メッセージ、`kind`、本文のフィールド、使う enum）。先頭に `protocolHash` を書く |
| EditorLink | `Runtime/EditorLink/EditorLink.vcxproj`、`pch.h` | 静的ライブラリ | この要件で作る（D-ENG-52。依存は Core、Scene、RenderPipeline）。`SDEngine.slnx`、Runtime.vcxproj、Runtime.Tests.vcxproj の参照に足し、リンクに `/WHOLEARCHIVE:EditorLink.lib` を足す（メッセージの自己登録を残す。FR-ECS-05 と同じ形） |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | `--emit-protocol <dir>` | 2 つのファイルを書いて終わる。D3D12 もウィンドウも作らない。ビルドの後工程で呼び、`Editor/Editor.Core/Protocol/` に書く（X-08、D-ENG-52） |
| 生成ツール | `Tools/ProtocolGen/`（`SDEngine.slnx` に足す） | `ProtocolGen`（C# のコンソール） | `Editor/Editor.Core/Protocol/protocol.json` から、メッセージの C# の型（`System.Text.Json` で読み書きする record）を `Editor/Editor.Core/Protocol/Generated/` に書く（D-ENG-52）。生成物はリポジトリに置き、手で直さない（X-08） |
| Editor.Core | `Schema/SchemaDocument.cs` | `SchemaDocument`、`ComponentSchema`、`FieldSchema`、`FieldCondition` | `schema.json` を読む。エディタはランタイムが止まっていても、このファイルで編集を続ける（Q-EDT-11）。`schemaHash` はファイルに書かれた値を読むだけで、C# では計算しない |
| Editor.Core | `Editor.Core.csproj`（変える） | `schema.json` のコピー | エディタが起動時に読む `schema.json` を、ビルドで `Build/bin/<構成>/` にコピーする |
| Editor.Core | `Inspector/InspectorViewModelBuilder.cs` | `InspectorViewModelBuilder`、`ComponentInspectorViewModel`、`FieldViewModel` | 型情報とコンポーネントの値（D-ECS-08 の汎用の入れ物）から、フィールドの行の ViewModel を作る。`visibleIf` / `enabledIf` をエディタで評価する。参照の種類（アセットの種類、エンティティ）を行に持たせる。Volume のフィールド（`{"override", "value"}`。D-VOL-07）は、override のチェックと値の 2 つを 1 行に持つ |

- この要件は、行の ViewModel（表示するか、使えるか、参照の種類、override）までを作る。WPF の部品と Inspector の画面は、型情報からの自動表示（FR-INS-03）で作る。
- ViewModel は `Editor.Core` に置き、WPF に依存しない（[csharp-editor](../../rules/csharp-editor.md)）。
- `schemaHash` と `protocolHash` は、ハッシュの欄を除いて、キーの順を決めて書いた JSON のバイト列の `Hash64` にする。C++ だけで計算してファイルに書く。接続時の照合（FR-EDT-16）は、この値を比べる。
- 生成物があるので、`Editor.Core` は `dotnet build` だけでも通る（X-08）。

### 手順

1. `Hash64` と `Mix64` を作り、共有のテスト用データ（`Tests/Data/Protocol/hash64_vectors.json`。バイト列と、hash64 と mix64 の期待値の一覧。D-TST-09。FR-EDT-14 の C# 版も同じファイルを使う）で確かめる（C# 側の実装と一致の確認は FR-EDT-14）。続けて `SchemaWriter` を作り、テスト用のコンポーネント（FR-ECS-05 の `TestLamp`）で中身のテストを書く（下の 1）。
2. 既定値の一致のテストを書く（下の 2）。登録された全コンポーネントで、`T{}` を JSON にした値と `schema.json` の既定値を比べる。
3. EditorLink のプロジェクトを作り、`MessageRegistry`、`ProtocolWriter` と、Runtime.exe の `--emit-protocol` を作る。Runtime.vcxproj のビルドの後工程で `--emit-protocol` を呼び、`Editor/Editor.Core/Protocol/` に書く。
4. 一致のテストを書く（下の 3）。`ChildProcess`（`Tests/Runtime.Tests/Common/`）で `Runtime.exe --emit-protocol <一時フォルダ>` を実行し、リポジトリの 2 つのファイルとバイト列で比べる。
5. `Tools/ProtocolGen/` を作り、見本の `protocol.json`（`Tests/Data/Protocol/`）から生成した結果を、置いてある期待値と比べるテストを書く。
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
    CHECK(schema.contains("schemaHash"));
}

TEST_CASE("schemaHash is the Hash64 of the schema without the hash field")
{
    auto schema = nlohmann::json::parse(SDEngine::WriteSchemaJson());
    const auto written = schema["schemaHash"].get<std::string>();
    schema.erase("schemaHash");
    CHECK(written == SDEngine::FormatHash(SDEngine::Hash64(AsBytes(schema.dump()))));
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
// Tests/Editor.Tests/ProtocolGen/ProtocolGenTests.cs（生成の結果。見本と期待値は Tests/Data/Protocol/）
[Fact]
public void SampleProtocol_GeneratesExpectedRecords() { /* 生成した文字列 == 置いてある期待値の .g.cs */ }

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
| 1. 列挙の CPU テスト | `TypeRegistryTests`（FR-ECS-05）、`SchemaWriterTests`、`Hash64Tests` | doctest の結果（`Build/test-log.txt`） |
| 2. Inspector の ViewModel の C# テスト | `InspectorViewModelBuilderTests` | xUnit の結果（`Build/test-log.txt`） |
| 3. 既定値の一致（全コンポーネント） | `SchemaWriterTests` の 2 つ目 | doctest の結果 |
| 4. リポジトリのファイル = 今の出力 | `EmitProtocolTests`（`Editor/Editor.Core/Protocol/` の 2 つのファイル）、`ProtocolGenTests` | doctest と xUnit の結果 |
| （規約）警告 0 | `RunTests.bat` の L0（C++ の警告、C# の `TreatWarningsAsErrors`） | `Build/test-results.txt` |

### 実装で確かめること

- Runtime.vcxproj の後工程から C# の生成ツールを呼ぶと、`dotnet` の起動の分だけビルドが遅くなる。遅ければ、`protocol.json` が変わったときだけ生成する。
- `--emit-protocol` の出力が、Debug と Release で同じバイト列になるか（登録の順に依存しないよう、型名の順に並べる）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- ファイルの置き場所: `protocol.json` と `schema.json` は `Editor/Editor.Core/Protocol/`、生成した C# は `Editor/Editor.Core/Protocol/Generated/`、生成ツールは `Tools/ProtocolGen/`（`SDEngine.slnx` に足す）。エディタが読む `schema.json` は、ビルドで `Build/bin/<構成>/` にコピーする。C++ のメッセージの登録は、おすすめの `Runtime/Core/Reflection/` ではなく、決定記録に従って `Runtime/EditorLink/Protocol/` に置く（D-ENG-52）。コンポーネントの型情報の書き出し（`SchemaWriter`）は Core に置く。
- `schemaHash` と `protocolHash`: キーの順を決めた JSON のバイト列の hash64（digest と同じ関数。X-17）を C++ だけで計算してファイルに書き、C# は書かれた値を読む。hash64 は、この要件で Core に作る。定義は FNV-1a 64 を 1 バイトずつ回し、最後に mix64 を掛けるもの（FR-EDT-14 と同じ）。digest に入れるときの GUID のバイト列（32 桁の表記の順の 16 バイト）は FR-EDT-14 で決める。
- FR-INS-03 との分け目: この要件は行の ViewModel（表示するか、使えるか、参照の種類、override）までを作る。WPF の部品と Inspector の画面は FR-INS-03 で作る。

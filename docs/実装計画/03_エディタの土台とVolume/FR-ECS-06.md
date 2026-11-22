# FR-ECS-06 エディタ側のデータ保持

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2）、§3.3 の決定（U-04、D-EDT-03、D-ECS-08、「手書きの窓口」）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節「型情報（N-21-07、X-05、X-08、X-18）」、[02_規約](../../仕様書/基盤/02_規約.md) §3.3、§3.4、決定記録（D-ENG-59。シーンのファイルは Unity と同じ YAML。D-ENG-61。YAML の細部と、シーンを Asset が読む分担。D-ENG-62。残った細部）、[csharp-editor](../../rules/csharp-editor.md)、規約から作った。C# は FR-EDT-02 の `SchemaDocument`、C++ は FR-ECS-05 の `ComponentRegistry`（クラス ID を持つ）と FR-ECS-02 の親子、FR-EDT-02 の `Hash64` の上に作る。

### 受け入れ条件（仕様書のまま）

1. C# のデータをシーンのファイル（Unity と同じ YAML。D-ENG-59）に保存し、ランタイムが読んで同じワールドになる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Data/EntityId.cs` | `EntityId` | エディタが発番する 128bit の GUID（U-04）。表記はハイフンなし小文字 16 進 32 桁（02_規約 §3.3）。`NewId()` は `Guid.NewGuid()` から作る |
| Editor.Core | `Data/ComponentData.cs` | `ComponentData` | 汎用の入れ物: 型の名前と、項目名から値（`JsonNode`。メッセージと型情報の既定値と同じ形）への表（D-ECS-08）。`CreateDefault(schema, typeName)` は型情報の既定値で埋める。`Validate(schema)` は型情報で検証する。コンポーネントごとの C# のクラスは作らない |
| Editor.Core | `Data/TransformView.cs`、`Data/EntityInfoView.cs` | `TransformView`、`EntityInfoView` | 手書きの型付きの窓口は、この 2 つだけ（Transform と EntityInfo。20_ECS §3.3）。中身は `ComponentData` を読み書きする |
| Editor.Core | `Data/EntityData.cs`、`Data/SceneDocument.cs` | `EntityData`、`SDEngine.Editor.Core.Data.SceneDocument` | エンティティ（ID、親、兄弟の順、コンポーネントの並び）とシーン（根の並び）。編集用の正のデータ（D-EDT-03）。`SceneDocument` はエディタで 1 つだけのクラスで、シーンの保存と読み込み（FR-EDT-09）が同じファイルに保存先と保存の操作を足す（別の `Scene/SceneDocument.cs` は作らない）。この要件で、`FilePath`（無ければ null）、`DisplayName`（ファイル名から拡張子を除いたもの。無ければ `Untitled`）、`IsDirty`（変更の通知のたびに真。`MarkSaved()` で偽）を持つ |
| Editor.Core | `Data/SceneDocument.cs`（上と同じ）、`Data/SceneChange.cs` | 変更の API と `Changed` イベント | 変更は `SceneDocument` の API だけで行う: `CreateEntity(id, parent, index, components)`、`DestroyEntity(id)`（子孫も）、`Reparent(id, parent, index)`、`AddComponent(id, data)`、`RemoveComponent(id, typeName)`、`SetFields(id, typeName, IReadOnlyList<(string Path, JsonNode? Value)>)`、`ReplaceAll(entities)`（読み込みと全体の読み直し）。1 回の呼び出しのあとに `event EventHandler<SceneChangedEventArgs> Changed` を 1 回出す。`SceneChangedEventArgs.Changes` は `SceneChange` の並び（`EntityCreated(Id, Parent, Index)`、`EntityDestroyed(Id)`（消えた子孫も 1 件ずつ）、`EntityReparented(Id, OldParent, NewParent, Index)`、`ComponentAdded(Id, TypeName)`、`ComponentRemoved(Id, TypeName)`、`FieldsChanged(Id, TypeName, Paths)`、`DocumentReplaced`）。受け手は、ランタイムへの送信（FR-EDT-03 の `EditCommandBuilder`）、Hierarchy（FR-HIE-01、FR-HIE-05）、選択の整理（FR-EDT-10）、Inspector。Undo のコマンド（FR-EDT-08）もこの API で変える |
| Editor.Core | `Data/SceneYaml.cs` | `SceneYaml.Write()`、`SceneYaml.Read()` | シーンのファイル（YAML）の読み書き（VYaml。D-ENG-15、D-ENG-59）。形は下の「シーンのファイルの形」。版はドキュメントごとの `serializedVersion`（D-ENG-59 (E)）。すべてのフィールドを明示して書く（X-18）。無くなったフィールドと未知のコンポーネントは保持して書き戻す（21 3.4 節） |
| Editor.Core | `Sync/Hash64.cs` | `Hash64` | C++ の `SDEngine::Hash64()`、`Mix64()`（FR-EDT-02）と同じ手順の C# 版。コンポーネントの fileID（エンティティの GUID の 16 バイトに型名の UTF-8 をつないだものの hash64。D-ENG-59 (B)、D-ENG-61 (5)）を作るので、この要件で作る（D-PH-17）。digest（FR-EDT-14）も使う |
| Scene | `Scene/EntityInfo.h` | `SDEngine::Scene::EntityInfo` | 名前、有効、Tag、Layer、Static（20_ECS §3.3「手書きの窓口」）。`SDENGINE_COMPONENT` で登録する。ファイルでは GameObject のドキュメントに書く（下の「シーンのファイルの形」）。Static は GameObject の `m_StaticEditorFlags`（D-ENG-61 (6)） |
| Asset | `Asset/SceneFile.h/.cpp` | `SDEngine::Asset::SceneFileData`、`SceneDocumentData`、`ParseSceneYaml()`、`EmitSceneYaml()`、`SceneFileError` | シーンの YAML を読んで CPU のデータを返す（D-ENG-61 (8)。Material と同じ分担。rapidyaml。D-ENG-14）。`SceneDocumentData` は 1 つのドキュメント（クラス ID、fileID、最上位の鍵、項目の木）。型の意味は知らない（Asset は Core だけを参照する）。`EmitSceneYaml()` は同じデータを YAML に書く（比べるためだけ。下の `WriteSceneYaml`） |
| Scene | `Scene/SceneLoader.h/.cpp` | `SDEngine::Scene::BuildWorld()`、`LoadSceneYaml()`、`SceneLoadError` | `BuildWorld()` は、Asset が返した `SceneFileData` から `Scene` を作る（D-ENG-61 (8)）。`LoadSceneYaml()` は `ParseSceneYaml()` と `BuildWorld()` をつなぐ入口。すべてのエンティティを作ってから、Transform の `m_Father` と `m_Children` で親子と並び順をつなぐ。各ドキュメントの `serializedVersion` が、その型の現行の版（FR-ECS-05 の `serialized_version`）でなければエラー（X-05）。`Result<void, SceneLoadError>`（何行目のどのエンティティかを持つ） |
| Scene | `Scene/SceneWriter.h/.cpp` | `SDEngine::Scene::WriteSceneYaml()` | ワールドを `SceneFileData` にし、`EmitSceneYaml()` でシーンのファイルの形に書く。ランタイムはシーンのファイルを書かない（D-EDT-03）ので、比べるためだけに使う（テストと、`DumpWorld`） |

- 例外は、シーンの読み込みの入口（アセットの読み込みの入口と同じ扱い）で捕まえて `Result` に変える（D-ENG-24、D-ENG-41）。rapidyaml の例外も同じ（D-ENG-14）。
- `EntityInfo` のメンバ名は、YAML の名前の自動の変換（FR-ECS-05 の `ToYamlName()`。D-ENG-59 (C)）で GameObject の項目になるものにする: `name` → `m_Name`、`is_active` → `m_IsActive`、`tag_string` → `m_TagString`、`layer` → `m_Layer`、`static_editor_flags` → `m_StaticEditorFlags`（D-ENG-61 (6)）。型情報の名前は、Unity のシリアライズ名から `m_` を除いたもの（`staticEditorFlags` など。D-ENG-61 (7)）。

#### シーンのファイルの形（D-ENG-59）

- 先頭に `%YAML 1.1` と `%TAG !u! tag:unity3d.com,2011:` を書き、オブジェクト 1 つを 1 ドキュメント `--- !u!<クラス ID> &<fileID>` にする（(A)）。
- エンティティは GameObject（クラス ID 1）のドキュメントにし、`m_Name`、`m_IsActive`、`m_TagString`、`m_Layer`、`m_Component`（コンポーネントの `{fileID: <ID>}` の並び）と、エンティティの GUID の `m_EntityGuid` を持つ（(B)）。
- コンポーネントは別のドキュメントにする。クラス ID は型情報の登録の値（FR-ECS-05）。114 の型は、最上位の鍵を `MonoBehaviour:` にし（D-ENG-61 (3)）、型名を `m_TypeName` に持つ（(A)）。項目の名前は型情報の名前の `m_` 付き（(C)）。どのコンポーネントのドキュメントも、持ち主の GameObject を `m_GameObject: {fileID: <ID>}` で指す（D-ENG-61 (3)）。
- 親子は Transform（クラス ID 4）の `m_Father`（根は親なし）と `m_Children`（兄弟の並び順）で、`{fileID: <ID>}` で指す（(B)）。`Parent` と `Children`（FR-ECS-02）は型情報に出さず、ここだけに書く。
- fileID は、GameObject はエンティティの GUID の下位 64 bit、コンポーネントはエンティティの GUID の 16 バイトに型名の UTF-8 をつないだものの hash64 にし、保存のたびに変わらないようにする（(B)、D-ENG-61 (5)）。符号付きの 64 bit 整数（10 進数）で書く（D-ENG-61 (5)）。
- ドキュメントの並びは、GameObject をエンティティの順（根から深さ優先で、親が先、兄弟は Hierarchy の並び順。D-ENG-62 (7)）に置き、それぞれの直後にそのコンポーネントを置く（D-ENG-61 (5)）。RenderSettings（`--- !u!104 &2`）は GameObject より前に置く（D-ENG-62 (3)。中身は FR-LGT-01 で足す）。
- エンティティ参照は GameObject の fileID で指し、無参照は `{fileID: 0}`。`m_Father` と `m_Children` だけは Transform の fileID で指す（D-ENG-62 (4)）。
- float は、読み戻すと同じ値になる最短の 10 進表記で書く（C++ は `std::to_chars`、C# は `"R"`。D-ENG-62 (5)）。C# が書いたファイルを C++ がバイト列まで同じに書き直せるようにする。
- Static は `m_StaticEditorFlags` に、入を `4294967295`（全ビット）、切を `0` で書き、読むときは 0 以外を入とする（D-ENG-62 (6)。作るときに Unity のファイルで値を確かめる）。
- 値は Unity と同じ書き方にする: bool は 0 / 1、enum は整数、ベクトルとクォータニオンは `{x: , y: , z: }`（2 次元と 4 次元も同じ形）、色は `{r: , g: , b: , a: }`（D-ENG-61 (1)。FR-ECS-05 の「YAML の値の書き方」）。アセット参照の `type` は、2 が本体が YAML のアセット、3 がインポートしたアセット（D-ENG-61 (4)）。
- 各ドキュメントに `serializedVersion`（その型の現行の版）を書く（(E)）。

見本（形の要点だけ）:

```yaml
%YAML 1.1
%TAG !u! tag:unity3d.com,2011:
--- !u!1 &<GUID の下位 64 bit>
GameObject:
  serializedVersion: 1
  m_EntityGuid: 0123456789abcdef0123456789abcdef
  m_Name: Root
  m_IsActive: 1
  m_TagString: Untagged
  m_Layer: 0
  m_StaticEditorFlags: 0
  m_Component:
  - component: {fileID: <hash64(GUID, "Transform")>}
--- !u!4 &<hash64(GUID, "Transform")>
Transform:
  serializedVersion: 1
  m_GameObject: {fileID: <GUID の下位 64 bit>}
  m_LocalPosition: {x: 0, y: 0, z: 0}
  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}
  m_LocalScale: {x: 1, y: 1, z: 1}
  m_Children:
  - {fileID: <子の Transform の fileID>}
  m_Father: {fileID: 0}
```

- この形のファイルを、テストシーン（`Tests/Scenes/<名前>.scene`。D-ENG-59 (E)）と、Editor.exe の `--test-scene <シーンのファイル>`（D-EDT-16）が使う。

### 手順

1. C# の `EntityId`、`ComponentData`、`EntityData`、`SceneDocument`（変更の API と `Changed`）を作る。変更の API ごとに `Changed` が 1 回出て、`Changes` の中身が正しいテスト（`Tests/Editor.Tests/Data/SceneDocumentChangedTests.cs`）を先に書く。型情報で既定値を埋め、検証するテストを先に書く（下の 2）。
2. `TransformView`、`EntityInfoView` を作る。
3. C# の `Hash64` を作り、FR-EDT-02 の共有のテスト用データ（`Tests/Data/Protocol/hash64_vectors.json`）で C++ と同じ値になるテストを書く（下の 4）。
4. `SceneYaml` を作り、見本のシーン（親子 3 段、Transform と EntityInfo とテスト用のコンポーネント）を書き、置いてある期待値のファイル（`Tests/Scenes/ecs06_three_levels.scene`）と一致するテストを書く（下の 3）。
5. C++ の Asset の `ParseSceneYaml`、`EmitSceneYaml` と、Scene の `EntityInfo`、`BuildWorld`、`LoadSceneYaml`、`WriteSceneYaml` を作る。同じ期待値のファイルを読み、ワールドを書き直した YAML が元と同じになるテストを書く（下の 1。受け入れ条件 1）。
6. 現行より古い `serializedVersion` のドキュメントを読むとエラーになるテストを足す。

### テストコード

```csharp
// Tests/Editor.Tests/Data/SceneYamlTests.cs（受け入れ条件 1 の前半: C# のデータをファイルに保存する）
[Fact]
public void SampleScene_IsWrittenToTheCommittedSceneFile()
{
    var schema = SchemaDocument.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));   // リポジトリの schema.json（D-ENG-52）
    var scene = SampleScenes.ThreeLevelHierarchy(schema);              // ID は固定の値
    var yaml = SceneYaml.Write(scene, schema);
    Assert.Equal(RepoFile.Read("Tests/Scenes/ecs06_three_levels.scene"), yaml);   // D-ENG-59 (E)
}

[Fact]
public void FileIds_AreTheGuidLow64BitsAndTheHashOfGuidAndTypeName() { /* 2 回書いても同じ fileID。hash64 の入力は GUID の 16 バイト＋型名の UTF-8（D-ENG-59 (B)、D-ENG-61 (5)） */ }

[Fact]
public void ComponentData_IsFilledWithSchemaDefaults_AndRejectsUnknownFieldTypes() { /* 既定値と検証 */ }

[Fact]
public void UnknownComponent_IsKeptAndWrittenBack() { /* 読んで書くと未知のコンポーネントのドキュメントが残る */ }

// Tests/Editor.Tests/Sync/Hash64Tests.cs（C++ と同じファイル）
[Fact]
public void Hash64_MatchesSharedVectors() { /* Protocol/hash64_vectors.json の全件 */ }
```

```cpp
// Tests/Runtime.Tests/Scene/SceneLoaderTests.cpp（受け入れ条件 1 の後半: ランタイムが読んで同じワールドになる）
TEST_CASE("the scene file written by the editor builds the same world in the runtime")
{
    const std::string text = ReadTextFile(std::filesystem::path(SDENGINE_TESTS_DIR) / "Scenes" / "ecs06_three_levels.scene");  // D-ENG-59、D-ENG-57
    SDEngine::Scene::Scene scene;
    REQUIRE(SDEngine::Scene::LoadSceneYaml(scene, text).has_value());

    CHECK(scene.GetEntityCount() == 3);
    CHECK(ChildGuids(scene, *scene.FindEntity(TestGuidFromText("..."))).size() == 1);
    // 「同じワールド」は、ワールドを書き直した YAML が元のファイルと同じこと（エンティティ、親、兄弟の順、全フィールドの値）で比べる
    CHECK(SDEngine::Scene::WriteSceneYaml(scene) == text);
}

TEST_CASE("a scene document with an old serializedVersion is an error in the runtime")
{
    // Transform のドキュメントの serializedVersion を 1 つ古くしたファイルは SceneLoadError になる（移行はエディタだけ。X-05）
}
```

- C# と C++ が同じファイル（`Tests/Scenes/ecs06_three_levels.scene`。D-ENG-59 (E)）を通して結ばれる: C# は「このファイルを書く」、C++ は「このファイルから同じワールドを作る」。
- digest（シーン全体送信と差分同期 FR-EDT-14）ができたら、このテストに digest の一致の確認も足す（FR-EDT-14 の作業で行う）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. C# のデータをファイルに保存 | `SceneYamlTests`、`Hash64Tests`（C#） | xUnit の結果（`Build/test-log.txt`） |
| 1. ランタイムが読んで同じワールド | `SceneLoaderTests`（C# が書くのと同じファイルを読み、書き直した YAML の一致で比べる） | doctest の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- VYaml が、Unity のタグ（`%TAG !u! tag:unity3d.com,2011:` と `--- !u!<クラス ID>`）とアンカー（`&<fileID>`）を読めて、同じ形で書けるか。読めなければ、ドキュメントの区切りの行だけを自前で読み書きし、本文を VYaml に渡す形にできるかを報告する。
- rapidyaml が、同じタグとアンカーと複数のドキュメントを読めるか。
- C# が書いたファイルを C++ がバイト列まで同じに書き直せるか（float の書き方、項目の並び、引用符の付け方）。合わなければ、比べ方（YAML の木どうしの比較）を報告する。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- シーンのファイルの形: D-ENG-59 で JSON（`{"schemaVersion": 1, "entities": [...]}`）から Unity と同じ YAML に変えた（上の「シーンのファイルの形」）。置き場所は `Tests/Scenes/<名前>.scene`（D-ENG-59 (E)）。
- 「同じワールド」の比べ方: C++ がワールドを書き直した YAML と元のファイルの一致で比べる。digest（FR-EDT-14）ができたら、digest の一致も足す。
- C# の `Hash64` は、コンポーネントの fileID に要るので、この要件で作る（D-PH-17。FR-EDT-14 は、これを使って digest を作る）。

### 決めたこと（2026-11-22。D-ENG-61）

- 値の書き方（bool は 0 / 1、enum は整数、`{x, y, z}`、`{r, g, b, a}`）、fileID は符号付きの 64 bit 整数、hash64 の入力（GUID の 16 バイト＋型名の UTF-8）、ドキュメントの並び（GameObject をエンティティの順に、直後にそのコンポーネント）、114 の最上位の鍵（`MonoBehaviour:`）と `m_GameObject`、Static は GameObject の `m_StaticEditorFlags`、型情報のフィールド名（Unity のシリアライズ名から `m_` を除く）は、Unity と同じにした（上の「シーンのファイルの形」）。
- シーンの YAML は Asset が読んで CPU のデータ（`SceneFileData`）を返し、Scene がそれでワールドを作る（`BuildWorld`）。

### 決めたこと（2026-11-22。D-ENG-62）

- エンティティ参照（GameObject の fileID、無参照は `{fileID: 0}`、`m_Father` と `m_Children` は Transform の fileID）、float（最短の 10 進表記）、Static の値（入は `4294967295`、切は `0`）、エンティティの順（根から深さ優先、親が先、兄弟は Hierarchy の並び順）は Unity と同じにした（上の「シーンのファイルの形」）。利用者の回答（2026-11-22）:「全部おすすめでいいよ」。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. `SceneDocument` はこの要件の `Data/SceneDocument.cs`（`SDEngine.Editor.Core.Data`）の 1 つにする。FR-EDT-09 は同じクラスに保存の操作を足し、`Scene/SceneDocument.cs` は作らない。シーン名（`DisplayName`）と未保存（`IsDirty`）はこの要件で持つので、Hierarchy のシーンの行（FR-HIE-01）は FR-EDT-09 を待たない。
2. 変更の通知は `SceneDocument.Changed`（1 回の API の呼び出しにつき 1 回、`SceneChange` の並び）にする。ランタイムへの送信、Hierarchy、選択の整理、Inspector、Undo の確かめ（FR-EDT-08）は、どれもこの通知を受ける。送信先の偽物は FR-EDT-05 の `FakeRuntimeChannel` にする（`FakeChangeSink` は作らない）。

# FR-PFB-02 シーンの PrefabInstance

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: 位置と名前を上書きし、コンポーネントを 1 つ足したインスタンスを持つシーンを書いて読み戻すと、上書きの一覧とエンティティが同じになる。2. 単体テスト（C#）: 書いたシーンに、インスタンスの中のエンティティの GameObject のドキュメントが（stripped 以外に）無い

### 今の形（2026-12-05 に調べた）

- `Editor/Editor.Core/Scene/SceneSerializer.cs` と `SceneYaml.cs` が、エンティティを GameObject とコンポーネントのドキュメントに書く。PrefabInstance（クラス ID 1001）は扱わない。
- `Data/EntityData.cs` に、インスタンスかどうかの情報は無い。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabInstanceData.cs`（足す） | `PrefabInstanceData`、`PropertyModification` | `m_SourcePrefab` の GUID、`m_TransformParent`、`m_Modifications`（target、propertyPath、value、objectReference）、消した・足したコンポーネントとエンティティ |
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabInstanceBuilder.cs`（足す） | `PrefabInstanceBuilder.Build` | 元の Prefab と上書きから、Hierarchy と Inspector に出すエンティティをメモリに作る。各エンティティに、元の Prefab の中の fileID を持たせる |
| Editor.Core | `Editor/Editor.Core/Data/EntityData.cs`（変える） | `EntityData.PrefabLink` | インスタンスの根と中のエンティティに、インスタンスと元の fileID を持たせる（普通のエンティティは null） |
| Editor.Core | `Editor/Editor.Core/Scene/SceneSerializer.cs`（変える） | `SceneSerializer` | 読むときは PrefabInstance を `PrefabInstanceBuilder` で展開し、書くときはインスタンスの中のエンティティを書かずに PrefabInstance と（要るときだけ）stripped のドキュメントを書く |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabInstanceSerializationTests.cs`（足す） | — | 受け入れ条件の 2 つ |

### 手順

1. テストを先に書く。
2. `PrefabInstanceData` と読み書きを足す。
3. `PrefabInstanceBuilder` で、読んだインスタンスをエンティティにする。
4. 書くときに、インスタンスの中のエンティティを PrefabInstance に戻す。

### テストコード

```csharp
[Fact]
public void SceneWithOverriddenInstance_RoundTrips()
{
    var (scene, prefabs) = PrefabTestData.SceneWithInstance(overridePosition: true, overrideName: true, addComponent: "Light");
    var text = SceneSerializer.Write(scene);
    var read = SceneSerializer.Read(text, prefabs);
    Assert.Equal(scene.Instances[0].Modifications, read.Instances[0].Modifications);
    Assert.Equal(scene.Entities.Select(e => e.Name), read.Entities.Select(e => e.Name));
}

[Fact]
public void WrittenScene_HasNoGameObjectDocumentsForInstanceContents()
{
    var (scene, _) = PrefabTestData.SceneWithInstance();
    var text = SceneSerializer.Write(scene);
    Assert.DoesNotContain(YamlDocs.GameObjects(text), d => !d.Stripped && d.BelongsToInstance);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 上書きの一覧とエンティティが読み戻しで同じ | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabInstanceSerializationTests"` | テストの結果の行 |
| 中のエンティティの GameObject が（stripped 以外に）無い | 同じコマンド | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- stripped のドキュメントを書く条件（インスタンスの下に足した子の `m_Father` が中の Transform を指すときなど）を、Unity の出力と並べて確かめる。

### 先に要るもの

- Prefab のファイル（FR-PFB-01）

### 確認したいこと

- `m_SourcePrefab` の参照の `type`: Unity は `type: 3` で書くが、D-ENG-61 (4) は「`type: 2` は本体が YAML のアセット」としている。仕様書は D-ENG-61 (4) に従うと書いたため、`type: 2` で書く。Unity と同じ `type: 3` にするなら、D-ENG-61 を置き換える決定が要る。

# FR-PFB-11 入れ子の Prefab

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: 中の Prefab の値を変えると、外の Prefab のインスタンスの値が変わる。2. 単体テスト（C#）: 循環になる入れ子を作る操作が断られ、ファイルが変わらない。3. ランタイムの単体テスト: 入れ子の Prefab のインスタンスを持つシーンを読むと、中の Prefab のエンティティまで展開される

### 今の形（2026-12-05 に調べた）

- Prefab のファイル（FR-PFB-01）からランタイムでの展開（FR-PFB-03）までは、Prefab の中に PrefabInstance が無い前提で作る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabSerializer.cs`（変える） | — | `.prefab` の中の PrefabInstance を読み書きする |
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabInstanceBuilder.cs`（変える） | — | 入れ子をたどって展開する |
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabDependencyGraph.cs`（足す） | `WouldCreateCycle` | 入れ子の循環を調べる。Prefab Mode でのインスタンスの配置と、Prefab の作成で使う |
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabStage.cs`（変える） | — | 中の Prefab を保存したとき、外の Prefab のインスタンスを作り直す |
| Asset | `Runtime/Asset/PrefabExpander.cpp`（変える） | — | 元の Prefab の中の PrefabInstance も展開する（循環は深さで止め、警告を出す） |
| Editor.Tests | `Tests/Editor.Tests/Prefab/NestedPrefabTests.cs`（足す） | — | 受け入れ条件 1、2 |
| Runtime.Tests | `Tests/Runtime.Tests/Asset/PrefabExpanderTests.cpp`（変える） | — | 受け入れ条件 3 |

### 手順

1. テストを先に書く。
2. エディタの読み書きと展開を入れ子に広げる。
3. 循環の検査を足す。
4. ランタイムの展開を入れ子に広げる。

### テストコード

```csharp
[Fact]
public void ChangingInnerPrefab_UpdatesOuterInstance()
{
    var ctx = PrefabTestContext.WithNestedInstance(outer: "Shelf", inner: "Box");
    ctx.EditPrefab("Assets/Box.prefab", "Transform", "m_LocalScale.x", 2f);
    Assert.Equal(2f, ctx.Entity("Box").Transform.Scale.X);
}

[Fact]
public void NestingThatCreatesCycle_IsRejected_FileUnchanged()
{
    var ctx = PrefabTestContext.WithNestedInstance(outer: "Shelf", inner: "Box");
    var before = ctx.Files.ReadText("Assets/Box.prefab");
    ctx.Stage.Open("Assets/Box.prefab");
    Assert.False(ctx.HierarchyDrop.CanDropAsset("Assets/Shelf.prefab"));
    Assert.Equal(before, ctx.Files.ReadText("Assets/Box.prefab"));
}
```

```cpp
TEST_CASE("Nested prefab instances are expanded")
{
    const auto source = MakeTextSource({{kShelfGuid, kShelfPrefabYaml}, {kBoxGuid, kBoxPrefabYaml}});
    const auto file = Asset::ParseSceneYaml(kShelfSceneYaml, source);
    REQUIRE(file);
    CHECK(CountEntities(*file, "Box") == 1);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 中の Prefab を変えると外のインスタンスが変わる | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~NestedPrefabTests"` | テストの結果の行 |
| 循環の入れ子が断られ、ファイルが変わらない | 同じコマンド | テストの結果の行 |
| ランタイムで入れ子まで展開される | `Build\tests\Debug\Runtime.Tests.exe -tc="*Nested prefab*"` | doctest の結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 外の Prefab から中の Prefab のエンティティを指す `propertyPath` の対象（fileID）の作り方を、Unity の出力と並べて確かめる。
- 入れ子の上書きの Apply の先を選ぶ動き（FR-PFB-08）が、この要件のデータでも通るか。

### 先に要るもの

- Unpack（FR-PFB-10）
- ランタイムでの展開（FR-PFB-03）

### 確認したいこと

- 無い。

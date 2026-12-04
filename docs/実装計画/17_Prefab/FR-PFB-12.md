# FR-PFB-12 Prefab Variant

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: Variant で上書きした値は元の Prefab を変えても変わらず、上書きしていない値は変わる。2. 単体テスト（C#）: Variant の `.prefab` に、元の Prefab の PrefabInstance のドキュメントがあり、GameObject のドキュメント（stripped 以外）が無い。3. ランタイムの単体テスト: Variant のインスタンスを持つシーンを読むと、Variant の上書きが入ったエンティティができる

### 今の形（2026-12-05 に調べた）

- Prefab の作成（FR-PFB-04）のダイアログは、Variant を選ばれたら断っている（この要件で作る）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabCreator.cs`（変える） | `CreateVariant` | 元の Prefab の PrefabInstance のドキュメントと上書きだけを持つ `.prefab` を作る |
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabSerializer.cs`（変える） | — | Variant の `.prefab` を読み書きする |
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabInstanceBuilder.cs`（変える） | — | Variant の元の Prefab をたどって展開する |
| Editor | `Editor/Editor/Project/ProjectPanel.xaml`（変える） | — | 右クリックメニューの Create の Prefab Variant |
| Asset | `Runtime/Asset/PrefabExpander.cpp`（変える） | — | Variant の `.prefab` をたどって展開する |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabVariantTests.cs`（足す） | — | 受け入れ条件 1、2 |
| Runtime.Tests | `Tests/Runtime.Tests/Asset/PrefabExpanderTests.cpp`（変える） | — | 受け入れ条件 3 |

### 手順

1. テストを先に書く。
2. `CreateVariant` と Variant の読み書き。
3. Project のメニューと、作成のダイアログの Variant をつなぐ。
4. ランタイムの展開。

### テストコード

```csharp
[Fact]
public void Variant_KeepsOverriddenValue_FollowsOthers()
{
    var ctx = PrefabTestContext.WithPrefab("Box");
    ctx.Creator.CreateVariant("Assets/Box.prefab", "Assets/Box Variant.prefab");
    ctx.EditPrefab("Assets/Box Variant.prefab", "Transform", "m_LocalScale.x", 2f);
    ctx.EditPrefab("Assets/Box.prefab", "Transform", "m_LocalScale.x", 5f);
    ctx.EditPrefab("Assets/Box.prefab", "Transform", "m_LocalPosition.y", 1f);
    var v = ctx.ReadExpanded("Assets/Box Variant.prefab").Root.Transform;
    Assert.Equal(2f, v.Scale.X);
    Assert.Equal(1f, v.Position.Y);
}

[Fact]
public void VariantFile_HasPrefabInstance_NoGameObjects()
{
    var ctx = PrefabTestContext.WithPrefab("Box");
    ctx.Creator.CreateVariant("Assets/Box.prefab", "Assets/Box Variant.prefab");
    var text = ctx.Files.ReadText("Assets/Box Variant.prefab");
    Assert.Single(YamlDocs.PrefabInstances(text));
    Assert.DoesNotContain(YamlDocs.GameObjects(text), d => !d.Stripped);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 上書きした値は変わらず、しない値は変わる | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabVariantTests"` | テストの結果の行 |
| Variant のファイルに PrefabInstance があり GameObject が無い | 同じコマンド | テストの結果の行 |
| ランタイムで Variant の上書きが入る | `Build\tests\Debug\Runtime.Tests.exe -tc="*Variant*"` | doctest の結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- Variant の Prefab Mode で、根の行がインスタンスとして（青で）出るか（Unity と同じ）。

### 先に要るもの

- 入れ子の Prefab（FR-PFB-11。PrefabInstance を持つ `.prefab` の読み書き）
- 上書きの Apply と Revert（FR-PFB-08。Apply の先を選ぶ）

### 確認したいこと

- 無い。

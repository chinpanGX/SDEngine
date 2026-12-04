# FR-PFB-05 Prefab の配置

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: Hierarchy へのドロップで、指定した親の下に、Prefab と同じ中身のインスタンスが 1 つでき、Undo で消える。2. 単体テスト（C#）: Scene View へのドロップで、指定した位置にインスタンスの根が置かれる

### 今の形（2026-12-05 に調べた）

- Hierarchy のドロップは `Editor/Editor.Core/Hierarchy/HierarchyDropHandler.cs`（FR-HIE-02 の規則）。Scene View へのモデルのドロップは `Editor/Editor.Core/Placement/ModelDropPlacer.cs`（FR-PLC-02）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Hierarchy/HierarchyDropHandler.cs`（変える） | — | Project の Prefab のドロップで、落とした位置にインスタンスを足す（1 つの Undo の操作） |
| Editor.Core | `Editor/Editor.Core/Placement/ModelDropPlacer.cs`（変える） | — | Prefab のドロップで、カーソルの下の面にインスタンスの根を置く |
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabInstantiator.cs`（足す） | `PrefabInstantiator.Place` | Prefab からインスタンスを作り、親と位置を決める（2 つのドロップから呼ぶ） |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabPlacementTests.cs`（足す） | — | 受け入れ条件の 2 つ |

### 手順

1. テストを先に書く。
2. `PrefabInstantiator` を足し、2 つのドロップから呼ぶ。

### テストコード

```csharp
[Fact]
public void DropOnHierarchy_CreatesInstanceUnderParent_UndoRemoves()
{
    var ctx = PrefabTestContext.WithPrefab("Box");
    ctx.HierarchyDrop.DropAsset("Assets/Box.prefab", target: ctx.Entity("Parent"), DropPosition.Inside);
    var box = Assert.Single(ctx.Entity("Parent").Children);
    Assert.Equal("Box", box.Name);
    ctx.Undo.Undo();
    Assert.Empty(ctx.Entity("Parent").Children);
}

[Fact]
public void DropOnSceneView_PlacesRootAtHitPoint()
{
    var ctx = PrefabTestContext.WithPrefab("Box");
    var box = ctx.ScenePlacer.DropPrefab("Assets/Box.prefab", hit: new Vector3(1, 0, 2));
    Assert.Equal(new Vector3(1, 0, 2), box.Transform.Position);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| Hierarchy へのドロップで 1 つでき、Undo で消える | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabPlacementTests"` | テストの結果の行 |
| Scene View へのドロップで指定した位置に置く | 同じコマンド | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- モデルの配置で使う当たり判定（ランタイムへの問い合わせ）を、Prefab でもそのまま使えるか。

### 先に要るもの

- Prefab の作成（FR-PFB-04）
- Hierarchy のドラッグ＆ドロップ（FR-HIE-02）
- モデルのドラッグ配置（FR-PLC-02）

### 確認したいこと

- 無い。

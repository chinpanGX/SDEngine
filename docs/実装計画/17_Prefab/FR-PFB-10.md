# FR-PFB-10 Unpack

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: 入れ子を持つインスタンスの Unpack で、外だけが普通のエンティティになり、中はインスタンスのままで、値は変わらない。Undo でインスタンスに戻る。2. 単体テスト（C#）: Unpack Completely で、インスタンスが 1 つも残らない

### 今の形（2026-12-05 に調べた）

- Hierarchy の右クリックメニューは `Editor/Editor.Core/Hierarchy/HierarchyCommands.cs`。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabUnpacker.cs`（足す） | `Unpack`、`UnpackCompletely` | インスタンスのつながりを外し、上書きの値をそのままエンティティに残す。Unpack は中の入れ子のインスタンスを残す。1 つの Undo の操作にする |
| Editor.Core | `Editor/Editor.Core/Hierarchy/HierarchyCommands.cs`（変える） | — | 右クリックメニューの Prefab の下に Unpack と Unpack Completely |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabUnpackTests.cs`（足す） | — | 受け入れ条件の 2 つ |

### 手順

1. テストを先に書く（入れ子のテストのデータは `.prefab` の文字列で用意する。入れ子を作る操作は入れ子の Prefab（FR-PFB-11）で作る）。
2. `PrefabUnpacker` とメニュー。

### テストコード

```csharp
[Fact]
public void Unpack_KeepsNestedInstances_AndValues_UndoRestores()
{
    var ctx = PrefabTestContext.WithNestedInstance(outer: "Shelf", inner: "Box");
    ctx.Edit("Shelf", "Transform", "m_LocalPosition.x", 3f);
    ctx.Unpacker.Unpack(ctx.Entity("Shelf"));
    Assert.Null(ctx.Entity("Shelf").PrefabLink);
    Assert.NotNull(ctx.Entity("Box").PrefabLink);
    Assert.Equal(3f, ctx.Entity("Shelf").Transform.Position.X);
    ctx.Undo.Undo();
    Assert.NotNull(ctx.Entity("Shelf").PrefabLink);
}

[Fact]
public void UnpackCompletely_LeavesNoInstances()
{
    var ctx = PrefabTestContext.WithNestedInstance(outer: "Shelf", inner: "Box");
    ctx.Unpacker.UnpackCompletely(ctx.Entity("Shelf"));
    Assert.All(ctx.Scene.Entities, e => Assert.Null(e.PrefabLink));
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| Unpack で外だけが普通になり、値は変わらず、Undo で戻る | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabUnpackTests"` | テストの結果の行 |
| Unpack Completely でインスタンスが残らない | 同じコマンド | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- Unpack したエンティティの ID を、インスタンスのときと同じに保つか（ランタイムの選択を保つため）。
- 入れ子の `.prefab` の読み込みが入れ子の Prefab（FR-PFB-11）より前に要るので、テストのデータを読める最小の形をここで作るか。作れなければ、FR-PFB-11 のあとに回すことを報告する。

### 先に要るもの

- Prefab Mode（FR-PFB-09。インスタンスの操作がそろったあと）

### 確認したいこと

- 無い。

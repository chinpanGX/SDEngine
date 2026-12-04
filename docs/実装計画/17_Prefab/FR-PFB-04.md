# FR-PFB-04 Prefab の作成

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: 作成の操作で `.prefab` と `.meta` ができ、元のエンティティがインスタンスになり、Undo で元に戻る（インスタンスでなくなる）。2. UI 自動化: Hierarchy のエンティティを Project へドロップすると、一覧に Prefab が出る

### 今の形（2026-12-05 に調べた）

- Hierarchy のドラッグは `Editor/Editor.Core/Hierarchy/HierarchyDropHandler.cs`、Project の一覧は `Editor/Editor/Project/ProjectPanel.xaml`。新しいアセットの名前の重複は `Assets/AssetNaming.cs`。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabCreator.cs`（足す） | `PrefabCreator.CreateFromEntity` | エンティティと子孫から `.prefab` と `.meta` を作り、元のエンティティをインスタンスにする。1 つの Undo の操作にする。すでにインスタンスなら、Original か Variant かを `IPrefabCreateChoice` で聞く |
| Editor | `Editor/Editor/Project/ProjectPanel.xaml`（変える） | — | Hierarchy のエンティティのドロップを受け、`PrefabCreator` へ渡す |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabCreatorTests.cs`（足す） | — | 受け入れ条件 1 |
| Editor.UiTests | `Tests/Editor.UiTests/Prefab/PrefabUiTests.cs`（足す） | — | 受け入れ条件 2。ドロップは UIA のパターンか `PostMessage` で行い、本物のマウスを使わない |

### 手順

1. テストを先に書く。
2. `PrefabCreator` を足し、名前は `AssetNaming` の規則を使う。
3. Project のドロップをつなぐ。

### テストコード

```csharp
[Fact]
public void CreateFromEntity_WritesPrefabAndLinksInstance_UndoRestores()
{
    var ctx = PrefabTestContext.WithEntity("Box");
    ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets");
    Assert.True(ctx.Files.Exists("Assets/Box.prefab") && ctx.Files.Exists("Assets/Box.prefab.meta"));
    Assert.NotNull(ctx.Entity("Box").PrefabLink);
    ctx.Undo.Undo();
    Assert.Null(ctx.Entity("Box").PrefabLink);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 作成で `.prefab` と `.meta` ができ、Undo で戻る | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabCreatorTests"` | テストの結果の行 |
| Project へのドロップで一覧に Prefab が出る | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~PrefabUiTests"` | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- Undo で、作った `.prefab` のファイルを消すか残すか（Unity は残す）。Unity と同じく残し、インスタンスのつながりだけを戻す。違う動きが要るなら報告する。
- UI 自動化で、Hierarchy から Project へのドラッグを UIA で起こせるか。起こせなければ、ドロップの ViewModel のコマンドを呼ぶ形にして報告する。
- Variant を選んだときは、Prefab Variant（FR-PFB-12）ができるまで断る。

### 先に要るもの

- シーンの PrefabInstance（FR-PFB-02）
- Project のフォルダツリーとアセット一覧（FR-PRJ-01）

### 確認したいこと

- 無い。

# FR-PFB-06 インスタンスの表示

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト: インスタンスの根と中の行が Prefab の表示の状態になり、普通のエンティティはならない。2. ViewModel テスト: Select で Project の選択が元の Prefab になる。3. UI 自動化: インスタンスを選ぶと、Inspector に Open、Select、Overrides のボタンが出る

### 今の形（2026-12-05 に調べた）

- Hierarchy の行は `Editor/Editor.Core/Hierarchy/HierarchyRowViewModel.cs` と `Editor/Editor/Hierarchy/HierarchyPanel.xaml`。Inspector のヘッダは `Editor/Editor.Core/Inspector/EntityHeaderViewModel.cs`（Inspector のヘッダ、FR-INS-01）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Hierarchy/HierarchyRowViewModel.cs`（変える） | `PrefabState`（None、Root、Inside、Missing） | 名前の色とアイコン、根の矢印を出すかを決める |
| Editor.Core | `Editor/Editor.Core/Inspector/PrefabHeaderViewModel.cs`（足す） | `OpenCommand`、`SelectCommand`、`OverridesCommand` | インスタンスを選んだときの Prefab の行。Select は Project の選択を元の Prefab にする |
| Editor.Core | `Editor/Editor.Core/Inspector/AssetInfoInspectorViewModel.cs`（変える） | `OpenPrefabCommand` | Project で Prefab を選んだときの「Open Prefab」 |
| Editor | `Editor/Editor/Hierarchy/HierarchyPanel.xaml`（変える） | — | 青い名前、赤い名前、アイコン、矢印 |
| Editor | `Editor/Editor/Inspector/InspectorPanel.xaml`（変える） | — | Prefab の行 |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabDisplayTests.cs`（足す） | — | 受け入れ条件 1、2 |
| Editor.UiTests | `Tests/Editor.UiTests/Prefab/PrefabUiTests.cs`（変える） | — | 受け入れ条件 3 |

### 手順

1. ViewModel のテストを先に書く。
2. 行とヘッダの ViewModel を足す。Open は、Prefab Mode（FR-PFB-09）ができるまで無効にしておく。
3. XAML をつなぎ、UI 自動化を書く。

### テストコード

```csharp
[Fact]
public void InstanceRows_HavePrefabState_PlainEntityDoesNot()
{
    var vm = PrefabTestContext.WithInstance("Box", child: "Lid").Hierarchy;
    Assert.Equal(PrefabState.Root, vm.Row("Box").PrefabState);
    Assert.Equal(PrefabState.Inside, vm.Row("Lid").PrefabState);
    Assert.Equal(PrefabState.None, vm.Row("Ground").PrefabState);
}

[Fact]
public void Select_SelectsSourcePrefabInProject()
{
    var ctx = PrefabTestContext.WithInstance("Box");
    ctx.InspectorFor("Box").PrefabHeader.SelectCommand.Execute(null);
    Assert.Equal("Assets/Box.prefab", ctx.Project.SelectedPath);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| インスタンスの行が Prefab の表示の状態になる | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabDisplayTests"` | テストの結果の行 |
| Select で Project の選択が元の Prefab | 同じコマンド | テストの結果の行 |
| Inspector に Open、Select、Overrides が出る | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~PrefabUiTests"` | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 青と赤の色の値を、Unity の画面で確かめてテーマのリソースに置く（仕様書のとおり）。

### 先に要るもの

- Prefab の配置（FR-PFB-05）
- Inspector のヘッダ（FR-INS-01）

### 確認したいこと

- 無い。

# FR-PFB-09 Prefab Mode

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト: Prefab Mode を開くと Hierarchy の根が Prefab の根になり、戻ると元のシーンの行に戻る。2. 単体テスト（C#）: 自動保存が入のとき、編集で `.prefab` が書かれ、シーンのインスタンスに反映する。3. 単体テスト（C#）: 自動保存が切で、保存していない変更があるときに閉じると、確認が呼ばれ、破棄を選ぶとファイルが変わらない。4. UI 自動化: Inspector の Open で Prefab Mode になり、パンくずリストと戻るボタンが出る

### 今の形（2026-12-05 に調べた）

- 開いているシーンは `Editor/Editor.Core/Scene/SceneDocument.cs`。保存していない変更の確認は `Scene/IUnsavedChangesPrompt.cs`（`UnsavedChoice`）。Scene View の上のバーは `Editor/Editor/SceneView/SceneViewToolbar.xaml`。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabStage.cs`（足す） | `PrefabStage.Open`、`Close`、`Save`、`AutoSave` | Prefab の中身を一時の `SceneDocument` として開き、Hierarchy と Scene View の対象を入れ替える。パンくずリストの段を積む。自動保存が入なら編集のたびに書き、元のシーンのインスタンスを作り直す |
| Editor.Core | `Editor/Editor.Core/Hierarchy/HierarchyViewModel.cs`（変える） | — | Prefab Mode の間は Prefab の根だけを出し、戻るボタンと名前を出す |
| Editor.Core | `Editor/Editor.Core/Inspector/PrefabHeaderViewModel.cs`（変える） | `OpenCommand` | インスタンスの表示（FR-PFB-06）で無効にしておいた Open をつなぐ |
| Editor | `Editor/Editor/SceneView/PrefabBreadcrumbBar.xaml`（足す） | — | パンくずリストと Auto Save、Save のボタン |
| Editor | `Editor/Editor/Hierarchy/HierarchyPanel.xaml`（変える） | — | Hierarchy の戻るボタンと Prefab の名前 |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabStageTests.cs`（足す） | — | 受け入れ条件 1〜3 |
| Editor.UiTests | `Tests/Editor.UiTests/Prefab/PrefabUiTests.cs`（変える） | — | 受け入れ条件 4 |

### 手順

1. テストを先に書く。
2. `PrefabStage` を足し、Hierarchy の対象を入れ替える。
3. 開き方（Project のダブルクリック、Hierarchy の矢印、Open、Open Prefab）をつなぐ。
4. パンくずリストと Auto Save の XAML。ランタイムへは、開いた Prefab を 1 つのシーンとして全体送りする。

### テストコード

```csharp
[Fact]
public void OpenAndBack_SwitchesHierarchyRoot()
{
    var ctx = PrefabTestContext.WithInstance("Box");
    ctx.Stage.Open("Assets/Box.prefab");
    Assert.Equal(new[] { "Box" }, ctx.Hierarchy.RootRows.Select(r => r.Name));
    ctx.Stage.Close();
    Assert.Contains(ctx.Hierarchy.RootRows, r => r.Name == "Ground");
}

[Fact]
public void AutoSaveOff_CloseWithChanges_DiscardKeepsFile()
{
    var ctx = PrefabTestContext.WithInstance("Box");
    ctx.Stage.AutoSave = false;
    ctx.Stage.Open("Assets/Box.prefab");
    var before = ctx.Files.ReadText("Assets/Box.prefab");
    ctx.Edit("Box", "Transform", "m_LocalPosition.x", 3f);
    ctx.Prompt.Answer = UnsavedChoice.Discard;
    ctx.Stage.Close();
    Assert.True(ctx.Prompt.WasAsked);
    Assert.Equal(before, ctx.Files.ReadText("Assets/Box.prefab"));
}
```

- 自動保存が入のときのテスト（受け入れ条件 2）も同じ形で書く。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 開くと Hierarchy の根が Prefab の根になり、戻ると元に戻る | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabStageTests"` | テストの結果の行 |
| 自動保存が入で書かれ、インスタンスに反映する | 同じコマンド | テストの結果の行 |
| 自動保存が切で閉じると確認が出て、破棄でファイルが変わらない | 同じコマンド | テストの結果の行 |
| Open で Prefab Mode になり、パンくずリストと戻るボタンが出る | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~PrefabUiTests"` | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- Prefab Mode の間の Undo の履歴を、シーンと分けるか（Unity は分ける）。分けるなら `UndoStack` を段ごとに持つ。
- Prefab Mode を閉じたあと、元のシーンを全体送りし直すか、インスタンスの差分だけを送るか。

### 先に要るもの

- 上書きの Apply と Revert（FR-PFB-08。インスタンスの作り直し）
- シーン全体送信と差分同期（FR-EDT-14）

### 確認したいこと

- 無い。

# FR-PFB-08 上書きの Apply と Revert

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: プロパティの Apply で、元の Prefab の値が変わり、上書きが消え、別のインスタンスの値も変わる。2. 単体テスト（C#）: コンポーネントの Revert で、そのコンポーネントの上書きだけが消える。3. 単体テスト（C#）: Apply All と Revert All が、それぞれ全部の上書きを元の Prefab に書く、全部を消す。4. UI 自動化: Overrides の一覧に、変えたコンポーネントが出る

### 今の形（2026-12-05 に調べた）

- 上書きは上書きの記録と太字（FR-PFB-07）の `PrefabOverrides` が持つ。元の Prefab のファイルは `PrefabSerializer`（FR-PFB-01）で書く。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabApplyRevert.cs`（足す） | `ApplyProperty`、`RevertProperty`、`ApplyComponent`、`RevertComponent`、`ApplyAll`、`RevertAll` | Apply は元の `.prefab` に書き、開いているシーンのほかのインスタンスを作り直す。入れ子のときは書き込む先の Prefab を引数で受ける |
| Editor.Core | `Editor/Editor.Core/Inspector/OverridesListViewModel.cs`（足す） | — | 上書きの一覧、元の値と今の値の並び、Apply All と Revert All |
| Editor.Core | `Editor/Editor.Core/Inspector/Rows/FieldRowViewModel.cs`（変える） | — | プロパティの右クリックメニューの Apply と Revert |
| Editor.Core | `Editor/Editor.Core/Inspector/EntityHeaderViewModel.cs`（変える） | — | コンポーネントの右クリックメニューの Apply と Revert |
| Editor | `Editor/Editor/Inspector/OverridesPopup.xaml`（足す） | — | Overrides の一覧の表示 |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabApplyRevertTests.cs`（足す） | — | 受け入れ条件 1〜3 |
| Editor.UiTests | `Tests/Editor.UiTests/Prefab/PrefabUiTests.cs`（変える） | — | 受け入れ条件 4 |

### 手順

1. テストを先に書く。
2. `PrefabApplyRevert` を足す（Undo の操作にする。Apply はファイルの書き込みも Undo で戻す）。
3. 一覧の ViewModel とメニュー、XAML。

### テストコード

```csharp
[Fact]
public void ApplyProperty_WritesPrefab_ClearsOverride_UpdatesOtherInstance()
{
    var ctx = PrefabTestContext.WithInstances("Box", count: 2);
    ctx.Edit("Box#0", "Transform", "m_LocalPosition.x", 3f);
    ctx.ApplyRevert.ApplyProperty(ctx.Instance("Box#0"), "m_LocalPosition.x");
    Assert.Equal(3f, ctx.ReadPrefab("Assets/Box.prefab").Root.Transform.Position.X);
    Assert.Empty(ctx.Instance("Box#0").Modifications);
    Assert.Equal(3f, ctx.Entity("Box#1").Transform.Position.X);
}
```

- コンポーネントの Revert、Apply All、Revert All も、同じ形で 1 つずつ書く。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| プロパティの Apply | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabApplyRevertTests"` | テストの結果の行 |
| コンポーネントの Revert | 同じコマンド | テストの結果の行 |
| Apply All と Revert All | 同じコマンド | テストの結果の行 |
| Overrides の一覧に変えたコンポーネントが出る | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~PrefabUiTests"` | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- Apply を Undo したときの `.prefab` の戻し方（書く前の文字列を持っておく）。ほかのシーンにあるインスタンスは開いたときに作り直されるので、開いているシーンだけを作り直せばよいか。

### 先に要るもの

- 上書きの記録と太字（FR-PFB-07）

### 確認したいこと

- 無い。

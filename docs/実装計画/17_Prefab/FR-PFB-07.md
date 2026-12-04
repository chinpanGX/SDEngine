# FR-PFB-07 上書きの記録と太字

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: インスタンスの位置を変えると、上書きの一覧にその `propertyPath` が入り、Undo で消える。2. ViewModel テスト: 上書きしたプロパティの行だけが太字の状態になる。3. UI 自動化: Inspector で値を変えると、その行の名前が太字になる

### 今の形（2026-12-05 に調べた）

- プロパティの編集は `Editor/Editor.Core/Inspector/Rows/FieldRowViewModel.cs` から Undo の `SetFieldsCommand`（`Editor/Editor.Core/Undo/`）を通る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabOverrides.cs`（足す） | `PrefabOverrides.Record`、`IsOverridden` | インスタンスの編集を `m_Modifications` に記録する。元と同じ値に戻しても消さない。コンポーネントの追加と削除、子の追加も記録する |
| Editor.Core | `Editor/Editor.Core/Inspector/Rows/FieldRowViewModel.cs`（変える） | `IsOverridden` | 太字と左端の青い線 |
| Editor.Core | `Editor/Editor.Core/Undo/SetFieldsCommand.cs`（変える） | — | インスタンスの編集のとき、上書きの記録も同じ Undo の操作に入れる |
| Editor | `Editor/Editor/Inspector/FieldTemplates.xaml`（変える） | — | `IsOverridden` で太字と線 |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabOverridesTests.cs`（足す） | — | 受け入れ条件 1、2 |
| Editor.UiTests | `Tests/Editor.UiTests/Prefab/PrefabUiTests.cs`（変える） | — | 受け入れ条件 3 |

### 手順

1. テストを先に書く。
2. `PrefabOverrides` を足し、編集の Undo の操作から呼ぶ。
3. 行の `IsOverridden` と XAML。

### テストコード

```csharp
[Fact]
public void EditingInstancePosition_RecordsOverride_UndoRemoves()
{
    var ctx = PrefabTestContext.WithInstance("Box");
    ctx.Edit("Box", "Transform", "m_LocalPosition.x", 3f);
    Assert.Contains(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_LocalPosition.x");
    ctx.Undo.Undo();
    Assert.DoesNotContain(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_LocalPosition.x");
}

[Fact]
public void OnlyOverriddenRow_IsBold()
{
    var ctx = PrefabTestContext.WithInstance("Box");
    ctx.Edit("Box", "Transform", "m_LocalPosition.x", 3f);
    var rows = ctx.InspectorFor("Box").Component("Transform").Rows;
    Assert.True(rows.Single(r => r.Path == "m_LocalPosition").IsOverridden);
    Assert.False(rows.Single(r => r.Path == "m_LocalScale").IsOverridden);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 位置を変えると上書きに入り、Undo で消える | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabOverridesTests"` | テストの結果の行 |
| 上書きした行だけ太字 | 同じコマンド | テストの結果の行 |
| Inspector で値を変えると太字になる | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~PrefabUiTests"` | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- `propertyPath` の形（`m_LocalPosition.x` のように成分ごと）を、Unity の出力と同じにする。ベクトルの行の太字は、成分のどれかが上書きなら太字にする。

### 先に要るもの

- インスタンスの表示（FR-PFB-06）
- 全編集操作の Undo / Redo（FR-EDT-08）

### 確認したいこと

- 無い。

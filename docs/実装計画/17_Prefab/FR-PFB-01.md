# FR-PFB-01 Prefab のファイル

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. 単体テスト（C#）: エンティティ 3 つ（親子あり、コンポーネントあり）の Prefab を書いて読み戻すと、同じ中身になり、書いた文字列がもう一度書いても変わらない。2. 単体テスト（C#）: `.prefab` の種類が「Prefab」になる

### 今の形（2026-12-05 に調べた）

- シーンの YAML は `Editor/Editor.Core/Scene/SceneYaml.cs`（読み書き）と `Data/YamlTree.cs` が扱い、ドキュメントの形は D-ENG-59、D-ENG-61、D-ENG-62。
- `.meta` と GUID は `Editor/Editor.Core/Assets/AssetDatabase.cs`、`AssetGuid.cs`（GUID と .meta）。種類は `Assets/AssetKind.cs` と `Project/AssetTypeResolver.cs`。
- Prefab のコードは、まだ無い。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabAsset.cs`（足す） | `PrefabAsset` | 根のエンティティ 1 つと子孫、コンポーネントを持つ。GUID は `.meta` から |
| Editor.Core | `Editor/Editor.Core/Prefab/PrefabSerializer.cs`（足す） | `PrefabSerializer.Write` / `Read` | `SceneYaml` のドキュメントの書き方を使い、`.prefab` の YAML を読み書きする。鍵の並びと fileID はシーンと同じ規則 |
| Editor.Core | `Editor/Editor.Core/Assets/AssetKind.cs`（変える） | `AssetKind.Prefab` | 種類を 1 つ足す |
| Editor.Core | `Editor/Editor.Core/Project/AssetTypeResolver.cs`（変える） | `AssetTypeResolver` | `.prefab` を「Prefab」にする |
| Editor.Tests | `Tests/Editor.Tests/Prefab/PrefabSerializerTests.cs`（足す） | — | 受け入れ条件の 2 つ |

### 手順

1. テストを先に書き、失敗を確かめる。
2. `PrefabAsset` と `PrefabSerializer` を足す。シーンの書き方を、Prefab からも呼べるように分ける（分けるだけで、シーンの出力は変えない）。
3. 種類を足す。
4. `Editor.Tests` の `Prefab` と `Scene` を回す（シーンの出力が変わっていないこと）。

### テストコード

```csharp
// Tests/Editor.Tests/Prefab/PrefabSerializerTests.cs
[Fact]
public void RoundTrip_ThreeEntitiesWithHierarchy_IsStable()
{
    var prefab = PrefabTestData.ThreeEntities();          // 親 1、子 2、MeshRenderer 付き
    var text = PrefabSerializer.Write(prefab);
    var read = PrefabSerializer.Read(text);
    Assert.Equal(prefab.Entities.Select(e => e.Name), read.Entities.Select(e => e.Name));
    Assert.Equal(text, PrefabSerializer.Write(read));     // もう一度書いても変わらない
}

[Fact]
public void PrefabExtension_ResolvesToPrefabKind()
    => Assert.Equal(AssetKind.Prefab, AssetTypeResolver.Resolve("Assets/Box.prefab"));
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 書いて読み戻すと同じで、書き直しても変わらない | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PrefabSerializerTests"` | テストの結果の行 |
| `.prefab` の種類が「Prefab」 | 同じコマンド | テストの結果の行 |
| （規約）シーンの出力が変わらない | `--filter "FullyQualifiedName~Scene"` | テストの結果の行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- シーンの書き方を分けるとき、既存のシーンのテスト（`Tests/Scenes/*.scene` の読み書き）の出力が 1 文字も変わらないか。

### 先に要るもの

- シーンの保存と読み込み（FR-EDT-09）
- GUID と .meta（FR-PRJ-05）

### 確認したいこと

- 無い（D-EDT-45 で決めた範囲で作る）。

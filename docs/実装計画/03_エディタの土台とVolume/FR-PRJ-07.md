# FR-PRJ-07 Project の検索

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節の「検索の絞り込み方」「`t:` に使える種類名」）、D-SCOPE-12、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。FR-PRJ-01 の `ProjectViewModel`、`AssetTypeResolver`、`IAssetFileSystem` の上に作る。エディタだけで動く。

### 受け入れ条件（仕様書のまま）

1. 絞り込み結果の ViewModel テスト（名前、種類、両方）。

要件の本文: 検索ボックスに入れた文字を名前に含むアセットを、フォルダをまたいで一覧に出す。`t:Material` のように書くと、アセットの種類で絞り込む（D-SCOPE-12）。`t:` の種類名は、アセットの型名を大文字小文字を区別せずに使う: `t:Scene`、`t:VolumeProfile`、`t:Material`、`t:RenderPipelineAsset`、`t:Texture2D`（`t:Texture` でも当たる）、`t:Model`（glTF、FBX）、`t:Mesh`（サブアセット）、`t:VRM`。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Project/AssetSearchQuery.cs` | `SDEngine.Editor.Core.Project.AssetSearchQuery.Parse(text)` | 検索文字を、名前の語と `t:` の種類に分ける。`t:` の種類名は大文字小文字を区別しない。`Texture` は `Texture2D` に当てる |
| Editor.Core | `Project/AssetSearch.cs` | `AssetSearch.Find(query, fileSystem)` | `Assets/` の下を、フォルダをまたいで調べる。種類は FR-PRJ-01 の `AssetTypeResolver` で決める |
| Editor.Core | `Project/ProjectViewModel.cs`（足す） | `SearchText`、`IsSearching` | 検索文字があるときは `Items` を検索結果にし、空に戻すと選んでいるフォルダの中身に戻す |
| Editor | `Panels/ProjectPanel.xaml`（足す） | — | 上の検索欄（S-06 の `[Search]`）を `SearchText` につなぐ |

- `t:Mesh`（サブアセット）は、`.meta` のサブアセットの表（FR-PRJ-05）が無いと一覧が作れない。このまとまりでは作らず、FR-PRJ-05 のあとに足す（「確認したいこと」の 1）。
- 検索はエディタのデータだけで作る（D-SCOPE-12 の理由）。ランタイムに問い合わせない。

### 手順

1. `AssetSearchQuery` のテストを先に書き（下の 1）、実装する。
2. `AssetSearch` と `ProjectViewModel` の検索のテストを先に書き（下の 2〜4）、実装する。
3. 検索欄をつなぐ。
4. `Tests\RunTests.bat` を回す。

### テストコード（`Tests/Editor.Tests/Project/`）

```csharp
// Project/ProjectSearchTests.cs
public class ProjectSearchTests
{
    private static InMemoryAssetFileSystem SampleAssets() => new(
        "Assets/Profiles/GlobalVolume.volumeprofile",
        "Assets/Profiles/Hall_Box.volumeprofile",
        "Assets/Models/Hall/Hall.gltf",
        "Assets/Textures/Hall_Floor.png",
        "Assets/Textures/Brick.dds");

    [Fact]   // 1
    public void Query_splits_name_terms_and_type_filters_case_insensitively()
    {
        var query = AssetSearchQuery.Parse("hall T:volumeprofile");
        Assert.Equal(["hall"], query.NameTerms);
        Assert.Equal(["VolumeProfile"], query.Types);
    }

    [Fact]   // 2（名前）
    public void Name_search_finds_assets_across_folders()
    {
        var project = new ProjectViewModel(SampleAssets()) { SearchText = "hall" };
        Assert.Equal(["Hall", "Hall_Box", "Hall_Floor"], project.Items.Select(item => item.Name).Order());
    }

    [Fact]   // 3（種類）
    public void Type_filter_narrows_by_asset_type_and_texture_matches_texture2d()
    {
        var project = new ProjectViewModel(SampleAssets()) { SearchText = "t:Texture" };
        Assert.Equal(["Brick", "Hall_Floor"], project.Items.Select(item => item.Name).Order());
    }

    [Fact]   // 4（両方）
    public void Name_and_type_together_must_both_match()
    {
        var project = new ProjectViewModel(SampleAssets()) { SearchText = "hall t:VolumeProfile" };
        Assert.Equal(["Hall_Box"], project.Items.Select(item => item.Name));
    }

    [Fact]
    public void Clearing_the_search_returns_to_the_selected_folder() { }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 決まっていない拡張子（FR-PRJ-01 の「確認したいこと」の 1）の種類は、テストに含めない。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 名前、種類、両方の絞り込み | `ProjectSearchTests` の 2〜4 | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| `t:Mesh` | このまとまりでは確かめない。FR-PRJ-05 のあとに足し、状態の補足に書く | — |

### 実装で確かめること

- 1 文字入れるたびに `Assets/` の下を全部調べると重くならないか。重ければ、一覧を覚えておいて、その中から探す。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`t:Mesh` をいつ作るか。** サブアセットの一覧は `.meta` の表（FR-PRJ-05、05 で作る）から作るので、03 では当たるものが無い。案: FR-PRJ-05 を作るときに `t:Mesh` を足し、そのときに受け入れ条件の「種類」のテストに 1 つ足す。
2. **語と種類の組み合わせ方。** 仕様書は「名前に含む」と「`t:` で種類」だけを書く。案: Unity と同じく、名前の語が複数あれば全部を含むもの（and）、`t:` が複数あればどれかに当たるもの（or）、名前の語と `t:` は and。名前は大文字小文字を区別しない。
3. **`t:` に知らない種類名を書いたとき。** 案: 何も当たらない（エラーは出さない。Unity と同じ）。

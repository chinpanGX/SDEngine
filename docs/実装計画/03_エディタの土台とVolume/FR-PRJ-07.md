# FR-PRJ-07 Project の検索

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節の「検索の絞り込み方」「`t:` に使える種類名」）、D-SCOPE-12、決定記録（D-ENG-53、D-PH-14）、[csharp-editor](../../rules/csharp-editor.md) から作った。FR-PRJ-01 の `ProjectViewModel`、`AssetTypeResolver`、`IAssetFileSystem` と、GUID と .meta（FR-PRJ-05）の `AssetDatabase`（`.meta` のサブアセットの表）の上に作る。エディタだけで動く。

D-PH-14 の並べ替えで、GUID と .meta（FR-PRJ-05）は、この要件より前になった。そのため `t:Mesh`（サブアセット）も、この要件で作る。シーンの保存と読み込み（FR-EDT-09）は、D-PH-16 の並べ直しでこの要件より後ろになったが、`t:Scene` に要るのは拡張子 `.scene` の対応だけ（拡張子は FR-EDT-09 の決めたことの 1 で決まっている）なので、この要件で `AssetTypeResolver` に `.scene` → Scene を足して作る（D-PH-17）。

### 受け入れ条件（仕様書のまま）

1. 絞り込み結果の ViewModel テスト（名前、種類、両方）。

要件の本文: 検索ボックスに入れた文字を名前に含むアセットを、フォルダをまたいで一覧に出す。`t:Material` のように書くと、アセットの種類で絞り込む（D-SCOPE-12）。`t:` の種類名は、アセットの型名を大文字小文字を区別せずに使う: `t:Scene`、`t:VolumeProfile`、`t:Material`、`t:RenderPipelineAsset`、`t:Texture2D`（`t:Texture` でも当たる）、`t:Model`（glTF、FBX）、`t:Mesh`（サブアセット）、`t:VRM`、`t:AnimationClip`（`.vrma`。D-ENG-53）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Project/AssetSearchQuery.cs` | `SDEngine.Editor.Core.Project.AssetSearchQuery.Parse(text)` | 検索文字を空白で区切り、名前の語（`NameTerms`）と `t:` の種類（`Types`）に分ける。`t:` の種類名は大文字小文字を区別しない。`Texture` は `Texture2D` に当てる。知らない種類名もそのまま `Types` に入れる（何にも当たらない） |
| Editor.Core | `Project/AssetSearch.cs` | `AssetSearch.Find(query, fileSystem, database)` | `Assets/` の下を、フォルダをまたいで調べる。種類は FR-PRJ-01 の `AssetTypeResolver` で決める。`t:Mesh` は、FR-PRJ-05 の `AssetDatabase` が読んだ `.meta` のサブアセットの表から、種類が Mesh の項目を候補にする。合う条件: 名前の語はすべてを含む（and）、`t:` はどれかに当たる（or）、名前の語と `t:` は and。名前は大文字小文字を区別しない |
| Editor.Core | `Project/AssetItemViewModel.cs`（足す） | `SubAssetFileId` | サブアセットの行のとき、親のアセットのパスと `fileID`（D-CNV-09 の `{"guid", "fileID"}` の片方）を持つ。名前はサブアセットの名前 |
| Editor.Core | `Project/ProjectViewModel.cs`（足す） | `SearchText`、`IsSearching` | 検索文字があるときは `Items` を検索結果にし、空に戻すと選んでいるフォルダの中身に戻す |
| Editor | `Project/ProjectPanel.xaml`（足す） | — | 上の検索欄（S-06 の `[Search]`）を `SearchText` につなぐ |

- 検索はエディタのデータだけで作る（D-SCOPE-12 の理由）。ランタイムに問い合わせない。
- `t:Scene` に要る拡張子 `.scene` の対応（FR-EDT-09 の決めたことの 1）は、この要件で `AssetTypeResolver` に足す（D-PH-17）。テストの `Hall.scene` は一時フォルダに置くファイルで、中身は読まない。シーンのファイルを書くこと、開くことは表で後ろの FR-EDT-09。
- `t:Material` と `t:RenderPipelineAsset` は、03 では当たるアセットが無い（Material は 06 のアセットの新規作成 FR-PRJ-04 と Material の Inspector FR-INS-08 で作る）。種類名の読み取りだけを作り、拡張子はそれぞれの要件で `AssetTypeResolver` に足す。

### 手順

1. `AssetSearchQuery` のテストを先に書き（下の 1）、実装する。
2. `AssetSearch` と `ProjectViewModel` の検索のテストを先に書き（下の 2〜7）、実装する。
3. `t:Mesh` のために、FR-PRJ-05 の `AssetDatabase` からサブアセットの一覧を取る窓口を使う。テストでは、サブアセットの表を持つ `.meta` を偽物のファイルシステムに置く。
4. 検索欄をつなぐ。
5. `Tests\RunTests.bat` を回す。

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
        "Assets/Textures/Brick.dds",
        "Assets/Motions/Hall_Walk.vrma",
        "Assets/Scenes/Hall.scene");

    private static ProjectViewModel Project(string search) =>
        ProjectSearchFixture.Create(SampleAssets(),
            subAssets: [("Assets/Models/Hall/Hall.gltf", "Hall_Pillar", "Mesh"), ("Assets/Models/Hall/Hall.gltf", "Hall_Arch", "Mesh")],
            search);   // サブアセットの表は FR-PRJ-05 の .meta の形で偽物に置く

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
        Assert.Equal(["Hall", "Hall", "Hall_Box", "Hall_Floor", "Hall_Walk"],
                     Project("HALL").Items.Where(item => item.SubAssetFileId is null).Select(item => item.Name).Order());
    }

    [Fact]   // 3（種類）
    public void Type_filter_narrows_by_asset_type_and_texture_matches_texture2d()
    {
        Assert.Equal(["Brick", "Hall_Floor"], Project("t:Texture").Items.Select(item => item.Name).Order());
        Assert.Equal(["Hall_Walk"], Project("t:AnimationClip").Items.Select(item => item.Name));
        Assert.Equal(["Hall"], Project("t:Scene").Items.Select(item => item.Name));
    }

    [Fact]   // 4（両方）
    public void Name_and_type_together_must_both_match()
    {
        Assert.Equal(["Hall_Box"], Project("hall t:VolumeProfile").Items.Select(item => item.Name));
    }

    [Fact]   // 5（種類: サブアセット）
    public void Mesh_type_lists_sub_assets_from_the_meta_table()
    {
        var items = Project("t:Mesh pillar").Items;
        Assert.Equal(["Hall_Pillar"], items.Select(item => item.Name));
        Assert.NotNull(items.Single().SubAssetFileId);
    }

    [Fact]   // 6
    public void Several_names_are_and_and_several_types_are_or()
    {
        Assert.Equal(["Hall_Floor"], Project("hall floor").Items.Select(item => item.Name));
        Assert.Equal(["Brick", "GlobalVolume", "Hall_Box", "Hall_Floor"],
                     Project("t:Texture t:VolumeProfile").Items.Select(item => item.Name).Order());
    }

    [Fact]   // 7
    public void Unknown_type_matches_nothing_without_error()
    {
        Assert.Empty(Project("t:Banana").Items);
    }

    [Fact]
    public void Clearing_the_search_returns_to_the_selected_folder() { }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 名前、種類、両方の絞り込み | `ProjectSearchTests` の 2〜7（種類には `t:Mesh`、`t:Scene`、`t:AnimationClip` を含む） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |

### 実装で確かめること

- 1 文字入れるたびに `Assets/` の下を全部調べると重くならないか。重ければ、一覧を覚えておいて、その中から探す。
- FR-PRJ-05 の `AssetDatabase` が、サブアセットの表（名前、種類、`fileID`）を外から読める形で持っているか。持っていなければ、読み出しの関数を `AssetDatabase` に足す。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `t:Mesh` は、FR-PRJ-05 を作ったあとに足し、受け入れ条件の「種類」のテストに 1 つ足す。D-PH-14 で FR-PRJ-05 がこの要件より前になったので、この要件の中で作る（上の 5）。
2. 語と種類の組み合わせ方は Unity と同じ: 名前の語が複数あれば全部を含むもの（and）、`t:` が複数あればどれかに当たるもの（or）、名前の語と `t:` は and。名前は大文字小文字を区別しない。
3. `t:` に知らない種類名を書いたときは、何も当たらない（エラーは出さない。Unity と同じ）。

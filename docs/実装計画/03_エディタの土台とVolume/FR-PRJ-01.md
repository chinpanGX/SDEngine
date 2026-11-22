# FR-PRJ-01 Project のフォルダツリーとアセット一覧

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節、S-06 の図）、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。エディタだけで動く（ランタイムが止まっていても一覧は動く。仕様書 3.5 節の「ランタイム停止中の Project」）。GUID と `.meta`（FR-PRJ-05）、ファイル監視（FR-PRJ-03）、新規作成（FR-PRJ-04）は 05 で作るので、ここでは作らない。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

要件の本文: フォルダツリーとアセット一覧（種類ごとのアイコン付き）、パンくず。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Project/ProjectViewModel.cs` | `SDEngine.Editor.Core.Project.ProjectViewModel` | `Root`（リポジトリ直下の `Assets/`。D-AST-05）、`Folders`（ツリー）、`SelectedFolder`、`Items`（選んだフォルダの中身）、`Breadcrumbs`、`NavigateCommand`（パンくずやツリーで移る） |
| Editor.Core | `Project/FolderNodeViewModel.cs` | `FolderNodeViewModel` | `Name`、`RelativePath`、`Children`、`IsExpanded` |
| Editor.Core | `Project/AssetItemViewModel.cs` | `AssetItemViewModel` | `Name`（拡張子を除く）、`RelativePath`、`AssetType`、`IconKey` |
| Editor.Core | `Project/AssetTypeResolver.cs` | `AssetTypeResolver.Resolve(path)` | 拡張子から種類を決める。種類の名前は 3.5 節の `t:` の名前と同じ（Scene、VolumeProfile、Material、RenderPipelineAsset、Texture2D、Model、VRM）。拡張子が決まっているのは `.volumeprofile`（VolumeProfile）。ほかの拡張子は「確認したいこと」の 1 |
| Editor.Core | `Project/IAssetFileSystem.cs` | `IAssetFileSystem`、`PhysicalAssetFileSystem` | フォルダとファイルの列挙の窓口。テストではメモリ上の偽物（`InMemoryAssetFileSystem`）に替える |
| Editor | `Panels/ProjectPanel.xaml(.cs)` | `ProjectPanel` | 左にフォルダツリー、右にアイコンと名前の一覧、上にパンくずと検索欄（検索は FR-PRJ-07）。サムネイルは作らない（D-SCOPE-11） |
| Editor | `Resources/AssetIcons.xaml` | — | 種類ごとのアイコン。アイコンは Material Symbols（Q-EDT-10。Unity のアイコンは使わない、NFR-08） |

- Material Symbols がまだ入っていなければ、ここで入れ、ライセンスの文を付けて資材の台帳に載せる（Q-EDT-10。[41_非機能](../../仕様書/品質/41_非機能.md) の NFR-08）。字形はアイコンセットの中から選ぶ。
- 一覧は、フォルダを開いたとき（移ったとき）に読む。外部の変更の自動の反映は FR-PRJ-03（05）。
- ドラッグ＆ドロップ（FR-PRJ-02）と Create のボタン（FR-PRJ-04）は、それぞれの要件で足す。

### 手順

1. `IAssetFileSystem` と偽物を作る。
2. `AssetTypeResolver` のテストを先に書き（下の 1）、実装する（決まった拡張子だけ）。
3. `ProjectViewModel` のテストを先に書き（下の 2〜4）、実装する。
4. `ProjectPanel` を作る。パネルは C# の属性で登録する（FR-EDT-11）。既定の置き場所は下段のタブ（FR-EDT-04 の S-01）。
5. `Tests\RunTests.bat` を回す。

### テストコード（`Tests/Editor.Tests/Project/`）

```csharp
// Project/ProjectViewModelTests.cs
public class ProjectViewModelTests
{
    private static InMemoryAssetFileSystem SampleAssets() => new(
        "Assets/Profiles/GlobalVolume.volumeprofile",
        "Assets/Profiles/Interior.volumeprofile",
        "Assets/Models/Sponza/Sponza.gltf",
        "Assets/Textures/Brick.png",
        "Assets/Scenes/");

    [Fact]   // 1
    public void Asset_type_comes_from_the_extension()
    {
        Assert.Equal("VolumeProfile", AssetTypeResolver.Resolve("Assets/Profiles/Interior.volumeprofile"));
    }

    [Fact]   // 2
    public void Folder_tree_mirrors_the_assets_folder()
    {
        var project = new ProjectViewModel(SampleAssets());
        Assert.Equal("Assets", project.Folders.Single().Name);
        Assert.Equal(["Models", "Profiles", "Scenes", "Textures"],
                     project.Folders.Single().Children.Select(folder => folder.Name));
    }

    [Fact]   // 3
    public void Selecting_a_folder_lists_its_assets_with_type_icons()
    {
        var project = new ProjectViewModel(SampleAssets());
        project.NavigateCommand.Execute("Assets/Profiles");
        Assert.Equal(["GlobalVolume", "Interior"], project.Items.Select(item => item.Name));
        Assert.All(project.Items, item => Assert.Equal("VolumeProfile", item.AssetType));
        Assert.All(project.Items, item => Assert.False(string.IsNullOrEmpty(item.IconKey)));
    }

    [Fact]   // 4
    public void Breadcrumbs_follow_the_selected_folder_and_navigate_back()
    {
        var project = new ProjectViewModel(SampleAssets());
        project.NavigateCommand.Execute("Assets/Models/Sponza");
        Assert.Equal(["Assets", "Models", "Sponza"], project.Breadcrumbs.Select(crumb => crumb.Name));
        project.NavigateCommand.Execute(project.Breadcrumbs[1].RelativePath);
        Assert.Equal("Assets/Models", project.SelectedFolder!.RelativePath);
    }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- `PhysicalAssetFileSystem` は、一時フォルダに作ったファイルで 1 つだけテストする（列挙の順と、`/` 区切りの相対パスにそろえること）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `ProjectViewModelTests`（ツリー、一覧と種類とアイコン、パンくず） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| ランタイム停止中も動く（3.5 節） | ViewModel がランタイムの接続に依存しない（テストはランタイム無しで通る） | 同上 |

- 実際の `Assets/` を開いた画面は、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- `Assets/` の下のファイルの数（資材を入れたあと）で、フォルダを開くときに UI が固まらないか。固まるなら列挙を非同期にする。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **Scene、Material、RenderPipelineAsset の拡張子と、ほかの拡張子の対応。** 仕様書が決めているのは `.volumeprofile` だけ。案: シーンの保存（FR-EDT-09）と新規作成（FR-PRJ-04）を作るときに決める。03 では、`.gltf` / `.glb` / `.fbx` を Model、`.png` / `.dds` を Texture2D、`.vrm` を VRM、`.volumeprofile` を VolumeProfile にし、ほかは種類なし（汎用のアイコン）で並べる。
2. **`.meta` を一覧に出すか。** 案: 出さない（Unity と同じ。`.meta` の扱いは FR-PRJ-05）。
3. **右の一覧に、子フォルダも並べるか。** S-06 の図はアセットだけを描く。案: Unity と同じく子フォルダも先頭に並べ、ダブルクリックで移る。
4. **シェーダ（`.hlsl`）の種類。** S-06 のツリーに Shaders があるが、`t:` の種類名（3.5 節）にシェーダが無い。案: 03 では種類なしで並べる。

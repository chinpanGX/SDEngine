# FR-INS-04 Add Component

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、S-03 の Add Component のポップアップ）、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。Volume に依存しない（仕様書 §2 の前後の関係、U-02）。カテゴリは型情報のコンポーネントの `category`（仕様書 3.4 節）。FR-INS-01〜03 の Inspector の上に作る。ほかの要件のクラスは、それぞれの作業の計画の名前で書いた（`UndoStack`、`IUndoableCommand`（FR-EDT-08）、`ComponentData.CreateDefault`（FR-ECS-06）、`SchemaDocument`（FR-EDT-02））。

### 受け入れ条件（仕様書のまま）

1. 追加を Undo できる。
2. ViewModel テスト: 検索文字による絞り込み、カテゴリごとの分類、追加済みのコンポーネントの無効フラグ。

要件の本文: Add Component（検索とカテゴリ付き。追加済みは灰色）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Inspector/AddComponentViewModel.cs` | `SDEngine.Editor.Core.Inspector.AddComponentViewModel` | ポップアップの中身。`SearchText`、`Categories`（カテゴリ名と項目の一覧）、`OpenCategory`（開いているカテゴリ。S-03 の「< Rendering」）、`VisibleItems`、`AddCommand`。`Categories` はカテゴリ名の順、カテゴリの中は表示名の順（Unity と同じ）。`SearchText` が空でないときは、表示名に検索文字を含む項目を、大文字と小文字を区別せずに、カテゴリをまたいだ 1 つの一覧（`VisibleItems`）にする（Unity と同じ） |
| Editor.Core | `Inspector/AddComponentItemViewModel.cs` | `AddComponentItemViewModel` | `DisplayName`、`TypeName`、`Category`、`IsAdded`、`IsEnabled`（= `!IsAdded`）。追加済みは灰色で選べない（S-03 の「(added)」） |
| Editor.Core | `Inspector/AddComponentCommand.cs` | `AddComponentCommand` | Undo のコマンド（`IUndoableCommand`。FR-EDT-08）。`ComponentData.CreateDefault`（FR-ECS-06）で型情報の既定値に埋めたコンポーネントを足す。Undo で外す。ランタイムへは FR-EDT-03 の経路で `AddComponent` / `RemoveComponent` を送る |
| Core | `Core/Reflection/TypeRegistry.cpp`（FR-ECS-05 で作るものに足す） | `RegisterComponent()` | `runtimeOnly` でないコンポーネントは `category` を必須にする。空なら登録の時点で `SDEngine::Check` で止める（エディタの側で「その他」のカテゴリを作らない） |
| Editor | `Inspector/AddComponentPopup.xaml(.cs)` | `AddComponentPopup` | 検索欄、カテゴリの一覧、カテゴリの中の一覧。Inspector の一番下の「Add Component」ボタンで開く |

- 一覧に出すのは、型情報の、エンティティに付けるコンポーネントだけ。`runtimeOnly` は出さない（21 の 3.4 節）。Volume のオーバーライドは Add Override（FR-INS-06）の側で扱う。一覧は `SchemaDocument.Components`（`schema.json` の `components`）だけから作り、`VolumeOverrides`（`volumeOverrides`。FR-VOL-01 で足す。D-VOL-14）は読まない。オーバーライドは別の節にあるので、ここで除く処理は要らない。
- 一覧の中身は、型情報に登録されたもので決まる。S-03 の図の Skinned Mesh Renderer、Reflection Probe などは、それぞれの機能を作るときに登録され、そのときに並ぶ（仕様書 S-03 の注）。ここで一覧を手で書かない（D-EDT-09、D-ENV-09）。
- 2 つ以上選んでいるときは Inspector に編集欄が出ない（FR-INS-01）ので、Add Component も出さない。

### 手順

1. `AddComponentItemViewModel` と `AddComponentViewModel` のテストを先に書く（下の 1〜3）。
2. カテゴリの分類、検索、追加済みの判定を実装する。
3. `AddComponentCommand` のテストを先に書き（下の 4）、実装する。
4. `AddComponentPopup` を作り、Inspector のボタンにつなぐ。
5. `Tests\RunTests.bat` を回す。

### テストコード（`Tests/Editor.Tests/Inspector/`）

```csharp
// Inspector/AddComponentTests.cs
public class AddComponentTests
{
    // テスト用の型情報: Rendering に Camera / Light / Mesh Renderer、Misc に Dummy（カテゴリ名はテストの中だけのもの）
    private static readonly SchemaSet Schema = SchemaFixtures.Components("""
        [{"type":"Camera","category":"Rendering","fields":[]},
         {"type":"Light","category":"Rendering","fields":[]},
         {"type":"MeshRenderer","category":"Rendering","fields":[]},
         {"type":"Dummy","category":"Misc","fields":[]}]""");

    [Fact]   // 1
    public void Components_are_grouped_by_their_category()
    {
        var vm = AddComponentFixture.Open(Schema, entityWith: []);
        Assert.Equal(["Misc", "Rendering"], vm.Categories.Select(category => category.Name));   // 名前の順
        Assert.Equal(["Camera", "Light", "Mesh Renderer"],
                     vm.Categories.Single(category => category.Name == "Rendering").Items.Select(item => item.DisplayName));
    }

    [Fact]   // 2
    public void Search_text_narrows_the_items_across_categories()
    {
        var vm = AddComponentFixture.Open(Schema, entityWith: []);
        vm.SearchText = "REN";   // 大文字と小文字を区別しない
        Assert.Equal(["Mesh Renderer"], vm.VisibleItems.Select(item => item.DisplayName));
        vm.SearchText = "m";     // カテゴリをまたいで 1 つの一覧
        Assert.Equal(["Camera", "Dummy", "Mesh Renderer"], vm.VisibleItems.Select(item => item.DisplayName).Order());
    }

    [Fact]   // 3
    public void Already_added_component_is_disabled()
    {
        var vm = AddComponentFixture.Open(Schema, entityWith: ["Light"]);
        var light = vm.AllItems.Single(item => item.TypeName == "Light");
        Assert.True(light.IsAdded);
        Assert.False(light.IsEnabled);
    }

    [Fact]   // 4（受け入れ条件 1）
    public void Adding_a_component_can_be_undone_and_redone()
    {
        var (scene, entity, undo, vm) = AddComponentFixture.OpenWithScene(Schema);
        vm.AddCommand.Execute(vm.AllItems.Single(item => item.TypeName == "Camera"));
        Assert.True(scene.HasComponent(entity, "Camera"));
        undo.Undo();
        Assert.False(scene.HasComponent(entity, "Camera"));
        undo.Redo();
        Assert.True(scene.HasComponent(entity, "Camera"));
    }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 足した直後のフィールドの値が型情報の既定値と一致することも、4 の中で確かめる。
- `runtimeOnly` でない全コンポーネントに `category` があることは、FR-EDT-02 の `SchemaWriterTests`（doctest。登録された全コンポーネントを回す）に 1 つの CHECK を足して確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 追加を Undo できる | `Adding_a_component_can_be_undone_and_redone` | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 2. 絞り込み、カテゴリ、無効フラグ | `AddComponentTests` の 1〜3 | 同上 |
| ランタイムにも足される | ランタイムとつないだ状態で Add Component を使い、FR-EDT-03 の送信のテスト（`AddComponent` が送られる）で確かめる | `Build/test-log.txt` |

- ポップアップの見た目は、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- ポップアップを閉じたときに検索文字を消すか。Unity と同じく、開くたびに空から始める形で作る。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 検索は、表示名に検索文字を含むものを、大文字と小文字を区別せずに出す。検索中はカテゴリをまたいで 1 つの一覧にする（Unity と同じ）。
2. `category` は型情報の登録で必須にし、無ければ C++ の登録の時点で `SDEngine::Check` で止める（エディタの側で「その他」のカテゴリを作らない）。`runtimeOnly` のコンポーネントは一覧に出さないので対象外。
3. カテゴリの並び順は名前の順（Unity の Add Component と同じ）。

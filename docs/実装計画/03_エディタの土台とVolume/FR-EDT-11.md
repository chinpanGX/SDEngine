# FR-EDT-11 パネル・エディタ拡張の属性とマクロ登録

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、D-EDT-09（C# の属性と C++ のマクロで自己登録する）、D-EDT-17 の (4)（`.vcxproj` に足す 1 行は数えない）、D-ECS-08（コンポーネントの C# のクラスは作らないので、CustomEditor は型の名前で指す）、[coding-style](../../rules/coding-style.md)（concepts、マクロの名前）から作った。C++ のシステムの自己登録（FR-ECS-03 の `SDENGINE_SYSTEM`。表で前にある）も、この要件で作る `AutoRegistry` の上に載せ替える。

### 受け入れ条件（仕様書のまま）

1. 新しいパネルを足すのに、既存ファイルの変更が要らない。
2. 判定: テストのアセンブリに、新しいファイル 1 つだけで足したダミーのパネル（C# の属性）を置き、C++ のテストに、新しいファイル 1 つだけで足したダミーの登録（マクロ）を置く。どちらも登録の一覧に現れることを L1 で確かめる（登録に既存のファイル（一覧や switch）の変更が要らないことの証拠にする）。「新しいファイル 1 つだけ」に、`.vcxproj` に足す 1 行は数えない（D-EDT-17）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Registration/EditorPanelAttribute.cs` | `SDEngine.Editor.Core.Registration.EditorPanelAttribute` | パネルの ViewModel に付ける。`Id`（ContentId）、`Title`。既定の置き場は持たない |
| Editor.Core | `Registration/CustomEditorAttribute.cs` | `CustomEditorAttribute` | コンポーネントの型の名前（`"Transform"` など。D-ECS-08）を受ける。Inspector（FR-INS-03）がその型の表示に使う ViewModel に付ける |
| Editor.Core | `Registration/PropertyDrawerAttribute.cs` | `PropertyDrawerAttribute` | フィールドの型（型情報の `ftype`。FR-EDT-02）を受ける。Inspector の 1 行を作る ViewModel に付ける |
| Editor.Core | `Registration/EditorRegistry.cs` | `EditorRegistry.Scan(IEnumerable<Assembly>)` | アセンブリの型を調べ、パネル、CustomEditor、PropertyDrawer の一覧を ID の順で返す。同じ ID が重なったら、重なった ID と型の名前を書いた `InvalidOperationException` を投げる（プログラムの誤り） |
| Editor | `Registration/EditorPanelViewAttribute.cs` | `EditorPanelViewAttribute` | パネルの画面（`UserControl`）に付け、どの ViewModel の画面かを示す。画面と ViewModel の対応にも一覧を持たない |
| Editor | `App.xaml.cs`、`Layout/LayoutPersistence.cs`（変える） | — | 起動時に `Editor` と `Editor.Core` のアセンブリを `Scan` し、パネルを ContentId で作る（FR-EDT-04）。重なりの例外はログに書いてから起動を止める。Window メニューに登録したパネルを並べる（FR-EDT-05 の `IShellCommands` の Window の一覧を差し替える）。既定レイアウトに無いパネルは、Window メニューから開いたときにフロートで出す |
| Core | `Core/AutoRegistry.h` | `SDEngine::AutoRegistry<Entry>`、`SDENGINE_AUTO_REGISTER` | 種類ごとの登録の一覧。`Add(Entry)` は静的な初期化のときに呼ばれ、`GetEntries()` は名前の順に並べた `std::span<const Entry>` を返す（翻訳単位をまたぐ初期化の順は決まらないので、登録順は使わない）。`Entry` には `requires` 節で `name` を持つことを求める（D-ENG-29）。最初の `GetEntries()` で名前の重なりを調べ、重なった名前をログに書いて `SDEngine::Check` で止める |
| Scene | `Scene/SystemRegistry.h/.cpp`（変える） | `SystemRegistry`、`SDENGINE_SYSTEM` | FR-ECS-03 で作った専用の一覧を `AutoRegistry<SystemDesc>` に置き換える。マクロの書き方と FR-ECS-03 のテストは変えない |

- 後でこの仕組みを使う登録: デバッグパネル（FR-DBG-01）、VolumeComponent と RenderFeature。それぞれの要件で `AutoRegistry<...>` の種類を足す。
- マクロの名前は `SDENGINE_` で始まる大文字（[coding-style](../../rules/coding-style.md)）。静的な初期化で確保してよい（起動のとき。D-ENG-37 の対象外）。
- C++ のテストのファイルを足すときの `.vcxproj` の 1 行は、受け入れ条件の「既存のファイルの変更」に数えない（D-EDT-17）。`.vcxproj` はワイルドカードにしない。

### 手順

1. 属性 3 つと `EditorRegistry` を作る。テストを先に書く（下の 1、2、5）。
2. 今あるパネル（FR-EDT-04 の 7 つの入れ物）に `[EditorPanel]` と `[EditorPanelView]` を付け、`LayoutPersistence` が一覧から作るようにする。
3. Window メニューに登録したパネルを並べ、FR-EDT-05 のテストに 1 行足す。
4. `Core/AutoRegistry.h` を作る。テストを先に書く（下の 3、4）。
5. `SystemRegistry` を `AutoRegistry` に載せ替え、FR-ECS-03 のテストがそのまま通ることを確かめる。
6. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```csharp
// 1. Tests/Editor.Tests/Registration/EditorRegistryTests.cs
[Fact]
public void ScanFindsPanelsCustomEditorsAndDrawers()
{
    var registry = EditorRegistry.Scan([typeof(EditorRegistryTests).Assembly]);
    Assert.Contains(registry.Panels, panel => panel.Id == "TestPanelA");
    Assert.Contains(registry.CustomEditors, editor => editor.ComponentType == "Transform");
}

// 5. 同じファイル。重なりは例外（重なりのダミーは、ほかのテストのアセンブリに入れない別の型の並びで作る）
[Fact]
public void DuplicatePanelIdsThrowWithBothTypeNames()
{
    var error = Assert.Throws<InvalidOperationException>(() => EditorRegistry.ScanTypes([typeof(DupA), typeof(DupB)]));
    Assert.Contains(nameof(DupA), error.Message);
    Assert.Contains(nameof(DupB), error.Message);
}

// 2. Tests/Editor.Tests/Registration/DummyPanelRegistration.cs（受け入れ条件 2。このファイル 1 つだけで足す）
[EditorPanel("DummyPanel", "Dummy")]
public sealed class DummyPanelViewModel { }

public sealed class DummyPanelRegistrationTests
{
    [Fact]
    public void PanelAddedInOneNewFileAppearsInTheRegistry()
    {
        var registry = EditorRegistry.Scan([typeof(DummyPanelViewModel).Assembly]);
        Assert.Contains(registry.Panels, panel => panel.Id == "DummyPanel");
    }
}
```

```cpp
// 3. Tests/Runtime.Tests/Core/AutoRegistryTests.cpp
TEST_CASE("AutoRegistry returns entries sorted by name regardless of registration order")
{
    const auto entries = SDEngine::AutoRegistry<TestEntry>::GetEntries();
    REQUIRE(entries.size() >= 2);
    CHECK(std::ranges::is_sorted(entries, {}, &TestEntry::name));
}

// 4. Tests/Runtime.Tests/Core/DummyAutoRegistration.cpp（受け入れ条件 2。このファイル 1 つだけで足す。.vcxproj の 1 行は数えない）
namespace
{
    SDENGINE_AUTO_REGISTER(TestEntry, DummyEntry, {.name = "DummyEntry"});
}

TEST_CASE("an entry registered in one new file appears in the registry")
{
    const auto entries = SDEngine::AutoRegistry<TestEntry>::GetEntries();
    CHECK(std::ranges::find(entries, std::string_view("DummyEntry"), &TestEntry::name) != entries.end());
}
```

- ダミーと、それを確かめるテストを同じ 1 つのファイルに置く。ほかのファイルがダミーの名前を知らないので、足すのにほかのファイルの変更が要らないことの証拠になる。
- C++ の名前の重なりは `Check` で止まる（プロセスが終わる）ので、L1 のテストは書かない。重なりを見つけたときにログを書くことは、コードを読んで確かめる。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1、2. C# の属性で足したパネルが一覧に出る | `DummyPanelRegistrationTests`、`EditorRegistryTests` | `Build/test-log.txt` の xUnit の結果 |
| 1、2. C++ のマクロで足した登録が一覧に出る | `DummyAutoRegistration.cpp`、`AutoRegistryTests`。足した差分が新しいファイルと `.vcxproj` の 1 行だけであることを `git diff --stat` で示す | `Build/test-log.txt` の doctest の結果、差分の一覧 |
| （載せ替え）システムの自己登録が変わらず動く | FR-ECS-03 のテスト | `Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 静的ライブラリ（RenderPipeline など）の中の登録が、どこからも参照されないオブジェクトファイルとしてリンカに捨てられないか。捨てられるなら `/WHOLEARCHIVE` などで残す方法を、FR-ECS-03 と同じにする。テストのダミーはテストの exe の中なので、この問題は起きない。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件の「既存のファイル（一覧や switch）」はソースのコードのことで、`.vcxproj` に足す 1 行は数えない（D-EDT-17 の (4)）。
2. `Core/AutoRegistry.h` を共通の土台にし、FR-ECS-03 の `SystemRegistry` もこれを使う（FR-ECS-03 は表で前にあるので、この要件で載せ替える）。
3. 登録の ID が重なったら、重なった ID と型の名前をログに書き、C# は例外、C++ は `SDEngine::Check` で止める。
4. 既定レイアウトに無いパネルは Window メニューに並べ、開いたらフロートで出す（属性に既定の置き場は持たせない）。

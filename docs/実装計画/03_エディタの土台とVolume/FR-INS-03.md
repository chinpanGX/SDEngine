# FR-INS-03 型情報からの自動表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2 と 3.4 節の「型情報の中身」、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節の「型情報」）、決定記録（D-PH-20。アセット参照の型の受け入れ条件を FR-INS-07 に移した）、規約から作った。型情報の登録（FR-ECS-05）と、型情報の書き出しと C# での読み込み（FR-EDT-02）の上に作る。FR-INS-02 の行の値の部品を、フィールドの型ごとに作る。

**参照の型（アセット参照とエンティティ参照）は、この要件では作らない。** アセット参照の型は GUID と .meta（FR-PRJ-05）が無いと作れないので、その受け入れ条件はアセット参照フィールドの割り当て（FR-INS-07）に移した（D-PH-20）。エンティティ参照の欄も、そのときにアセット参照と一緒に作る（要件の型の一覧はエンティティ参照を挙げていない。最初に使うのは「再生中のカメラ」FR-PLAY-03 の Orbit Camera の Target）。

### 受け入れ条件（仕様書のまま）

1. 型ごとに作られる ViewModel のテスト（アセット参照の型は、「アセット参照フィールドの割り当て」（FR-INS-07）で確かめる。D-PH-20）。
2. C++ の構造体の既定値と、型情報の既定値が一致するテスト。

（1 の括弧の中は D-PH-20 の文から書いた。仕様書が直ったら、その文に合わせる。）

要件の本文: int / float / bool / enum / Vector2〜4 / Color（HDR）/ 文字列 / アセット参照。Range / Min / Header / Tooltip / HideInInspector に対応する。メタ情報は `min`、`max`、`range`、`tooltip`、`header`、`hideInInspector`、`hdr`、`showAlpha`、`unit`、`step`。条件付き表示は `visibleIf` / `enabledIf`（1 つのフィールドとの比較と、その and / or だけ。評価はエディタ）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Inspector/Fields/*.cs` | `BoolFieldViewModel`、`IntFieldViewModel`、`FloatFieldViewModel`、`EnumFieldViewModel`、`VectorFieldViewModel`、`ColorFieldViewModel`、`StringFieldViewModel` | 型ごとの部品。FR-INS-02 の `FieldRowViewModel`（実装済みの FR-EDT-02 の `FieldViewModel` を包む行。名前、ラベル、表示するか、使えるか）の派生にし、型ごとの値の扱いを足す。`FieldViewModel` は `sealed` のまま継がず、値の読み書きは包んだ `FieldViewModel` の `Value` と `SetValue` を通す（確定は `SetFieldsCommand`）。float と int は `min`、`max` に丸め、`range` があればスライダー（`IsSlider`）、`step` はドラッグと矢印の刻み、`unit` は値の右に出す。enum は型情報の enum の値の一覧。Vector は 2〜4 の要素（X、Y、Z、W）。Color は `hdr` と `showAlpha`。丸めはエディタが行う。`tooltip` はラベルに出す。それぞれに `PropertyDrawerAttribute`（FR-EDT-11）で `ftype` を付け、`InspectorViewModelBuilder` が型ごとに選ぶ |
| Editor.Core | `Inspector/Fields/HeaderRowViewModel.cs` | `HeaderRowViewModel`（FR-INS-02 の `InspectorRowViewModel` の派生） | `meta.header` の見出しの行（Unity の Header と同じ）。`Text`（= `Label`）。`ComponentInspectorViewModel.Rows`（FR-INS-02）の、`header` を持つフィールドの行の前に入れる。実装済みの `Fields`（`IReadOnlyList<FieldViewModel>`）には入れない |
| Editor.Core | `Inspector/InspectorViewModelBuilder.cs`（FR-EDT-02 で作ったものに足す） | `ComponentInspectorViewModel.Rows`、`Field<T>(name)` | `Rows`（FR-INS-02）の作り方を広げる: `ftype` から型ごとの部品を選び、見出しの行を入れ、`hideInInspector` のフィールドは行を作らない。`ftype` が `ref` のフィールド（アセット参照 `{"kind":"asset"}` とエンティティ参照 `{"kind":"entity"}`）と `list` は、この要件では行を作らない（下の注。FR-INS-07 で作る）。`Field<T>(name)` は、その名前の行を型ごとの部品として返す（FR-INS-05 のテストが使う。実装済みの `Field(name)` は `FieldViewModel` を返すまま残す）。`visibleIf` / `enabledIf` の評価は実装済みの `FieldViewModel.IsVisible` / `IsEnabled`（FR-EDT-02 の `FieldCondition`）を行が読む |
| Editor | `Inspector/FieldTemplates.xaml` | — | 型ごとの DataTemplate。スライダーのドラッグは、離したときに Undo 1 回（D-EDT-10。FR-EDT-08 の `UndoTransaction`） |
| テスト | FR-EDT-02 の `SchemaWriterTests` | — | 受け入れ条件 2。登録された全コンポーネントで、`T{}` を JSON にした値と `schema.json` の既定値が一致する（FR-EDT-02 の受け入れ条件 3 と同じテスト）。新しくは作らず、この要件の証拠にも使う。FR-INS-05 で足すコンポーネントも、このテストに自動で入る |

- 型情報の C# の読み込み（`SchemaDocument`、`ComponentSchema`、`FieldSchema`、`FieldCondition`）と、フィールドの ViewModel の組み立て（`InspectorViewModelBuilder`、`FieldViewModel`）は FR-EDT-02 で作ってある（実装済み・検証済み）。FR-INS-02 が画面の行（`Rows`、`FieldRowViewModel`）を足し、FR-INS-03 が型ごとの部品（`FieldRowViewModel` の派生）と見出しの行と画面を足す。実装済みのクラスの形（`FieldViewModel` の `sealed`、`Fields` の型）は変えない。
- コンポーネントのデータは汎用の入れ物（`ComponentData`。D-ECS-08、FR-ECS-06）。部品は、フィールド名で入れ物を読み書きし、確定を `SetFieldsCommand`（FR-EDT-08）にする。

### 手順

1. FR-EDT-02 の型情報の読み込みで、テスト用の小さな `schema.json` の形の JSON（`SchemaFixtures`）を読めることを確かめる。
2. 型ごとの部品を 1 つずつ、テストを先に書いて作る（下の 1〜5）。
3. `InspectorViewModelBuilder` に、見出しの行、`hideInInspector`、型ごとの部品の選び方を足す（下の 5、6）。
4. FR-EDT-02 の既定値のテスト（`SchemaWriterTests`）が通っていることを確かめる。
5. `FieldTemplates.xaml` を作り、実際のパネルで型ごとの部品が出ることを確かめる。`Tests\RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Inspector/FieldViewModelTests.cs
public class FieldViewModelTests
{
    [Fact]   // 1
    public void Float_with_range_is_a_slider_and_is_clamped()
    {
        var vm = (FloatFieldViewModel)FieldFixture.Create("""{"name":"scatter","ftype":"float","default":0.7,"meta":{"range":[0,1]}}""");
        Assert.True(vm.IsSlider);
        vm.Commit(1.5f);
        Assert.Equal(1.0f, vm.Value);
    }

    [Fact]   // 2
    public void Float_with_min_is_clamped_from_below_and_shows_its_unit()
    {
        var vm = (FloatFieldViewModel)FieldFixture.Create("""{"name":"intensity","ftype":"float","default":1,"meta":{"min":0,"unit":"lux"}}""");
        vm.Commit(-3.0f);
        Assert.Equal(0.0f, vm.Value);
        Assert.Equal("lux", vm.Unit);
    }

    [Theory]  // 3
    [InlineData("int", typeof(IntFieldViewModel))]
    [InlineData("bool", typeof(BoolFieldViewModel))]
    [InlineData("string", typeof(StringFieldViewModel))]
    [InlineData("vec3", typeof(VectorFieldViewModel))]
    public void Each_ftype_creates_its_view_model(string ftype, Type expected) { /* 既定値も型情報どおり */ }

    [Fact]   // 4
    public void Enum_lists_the_schema_values_and_color_keeps_hdr_and_alpha_flags() { }

    [Fact]   // 5
    public void Header_meta_adds_a_heading_row_and_hidden_fields_get_no_row()
    {
        var component = InspectorViewModelBuilder.Build(SchemaFixtures.Component("""
            [{"name":"a","ftype":"float","default":0,"meta":{"header":"Emission"}},
             {"name":"b","ftype":"float","default":0,"meta":{"hideInInspector":true}}]"""), SchemaFixtures.EmptyData);
        Assert.Collection(component.Rows,
            row => Assert.Equal("Emission", Assert.IsType<HeaderRowViewModel>(row).Text),
            row => Assert.Equal("a", Assert.IsType<FloatFieldViewModel>(row).Name));
        Assert.Equal(["a", "b"], component.Fields.Select(field => field.Name));   // 実装済みの Fields は全フィールドのまま
    }

    [Fact]   // 6
    public void VisibleIf_follows_the_compared_field()
    {
        // spotAngle に visibleIf {"field":"type","op":"==","value":"Spot"}。type を Spot にすると見え、Directional で消える
    }
}
```


- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- Tooltip、`step`、`enabledIf`、`and` / `or` も、1 つずつテストを置く。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 型ごとの ViewModel のテスト | `FieldViewModelTests`（アセット参照を除く全型と、メタ情報、条件付き表示） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 2. C++ の既定値と型情報の既定値の一致 | FR-EDT-02 の `SchemaWriterTests`（doctest。全コンポーネント） | `Build/test-log.txt` の doctest の結果 |
| アセット参照の型 | この要件の受け入れ条件ではない。FR-INS-07 の受け入れ条件で確かめる（D-PH-20） | — |

### 実装で確かめること

- float の比較と表示。JSON の float は有効桁 9 桁（21 の 3.4 節）なので、C++ の初期値と型情報の既定値の比べ方は、JSON の値どうしの完全一致で足りるか。
- スライダーのドラッグ中の値を、ランタイムへ送るか（見た目の反映）、離したときだけ送るか。Undo は離したときに 1 回（D-EDT-10）。送信の間引きは FR-EDT-03 の決まりに従う。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. エンティティ参照（`{"kind":"entity"}`）の欄は、FR-PRJ-05 と FR-INS-07 のあとに、アセット参照と一緒に作る（エンティティ参照を最初に使う Orbit Camera の Target は、再生中のカメラ（FR-PLAY-03）で足すため）。この要件では、`ref` のフィールドは行を作らない。
2. 行の形（2026-11-23。実装済みのコードに合わせた）: 実装済みの `FieldViewModel` は `sealed`、`ComponentInspectorViewModel.Fields` は `IReadOnlyList<FieldViewModel>`（FR-EDT-02。検証済み）。作り直さず、型ごとの部品は FR-INS-02 の `FieldRowViewModel`（`FieldViewModel` を包む）の派生にし、見出しの行と合わせて `Rows`（`InspectorRowViewModel` の並び）に並べる。`FieldFixture.Create` は型情報の 1 フィールドから `FieldRowViewModel` を返す（中で `InspectorViewModelBuilder.Build` を使う）。

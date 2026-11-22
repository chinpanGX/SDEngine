# FR-INS-05 基本コンポーネントの Inspector 表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、S-03 の図と注）、[02_規約](../../仕様書/基盤/02_規約.md) の回転と角度の決まり、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、決定記録、規約から作った。FR-INS-01〜04 の Inspector と、親子関係と Transform システム（FR-ECS-02。Transform）、エディタ側のデータ保持（FR-ECS-06。Transform の手書きの窓口、D-ECS-08）の上に作る。

### 受け入れ条件（仕様書のまま）

1. Transform / Light / Camera を編集して Undo できる。
2. UI 自動化（FlaUI）: Transform、Light、Camera、Mesh Renderer の項目が、S-03 の並びと名前で存在する（画素は判定しない。期待値は 02 の S-03 から作る）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/Light.h`、`Scene/Camera.h`、`Scene/MeshRenderer.h`（フィールドは「確認したいこと」の 1） | `SDEngine::Scene::Light`、`Camera`、`MeshRenderer` | データだけの構造体（D-ECS-05）。FR-ECS-02 の `Scene/Transform.h` と同じく `SDENGINE_COMPONENT`（FR-ECS-05）で登録し、`category` は Rendering（S-03 のポップアップ）。名前は Unity と同じ（D-CNV-06）。光の単位は物理単位（D-CNV-04）。Camera は Volume Mask（LayerMask。既定は全 Layer）を持つ（S-03 の注） |
| Editor.Core | `Inspector/TransformEditorViewModel.cs` | `SDEngine.Editor.Core.Inspector.TransformEditorViewModel` | Transform の手書きの窓口 `TransformView`（FR-ECS-06）を使う Inspector。`CustomEditorAttribute("Transform")`（FR-EDT-11）を付ける。Position、Rotation、Scale を軸ラベル付きの 3 つの数値欄で出す（S-03 の注）。Rotation はクォータニオンをオイラー角（度、Z → X → Y の順に回す）で出し、入力をクォータニオンに戻す（02_規約）。数値の確定ごとに `SetFieldsCommand`（FR-EDT-08）で Undo 1 回（Q-EDT-12） |
| Editor.Core | `Math/EulerAngles.cs` | `EulerAngles.FromQuaternion`、`EulerAngles.ToQuaternion` | Unity と同じ順序（Z、X、Y）の変換 |
| Editor.Core | `Inspector/LayerMaskFieldViewModel.cs` | `LayerMaskFieldViewModel` | Camera の Volume Mask の欄。Nothing、Everything と、Layer ごとのチェック（仕様書 3.4 節の「LayerMask の選び方」）。Layer の名前は FR-INS-01 の `TagLayerDefaults` |
| Editor | `Panels/Inspector/TransformEditor.xaml` | — | 3 行 × X / Y / Z の数値欄 |
| UI テスト | `Tests/Editor.UiTests/Inspector/BasicComponentsTests.cs` | — | 受け入れ条件 2。FlaUI で本物の Editor.exe を起動し、要素（AutomationId）の存在、ラベル、並び順を確かめる。画素は見ない |

- Light、Camera、Mesh Renderer の Inspector は、FR-INS-03 の型情報からの自動表示で出す（手書きの Inspector を作らない）。手書きは Transform だけ（D-ECS-08 の窓口は Transform と EntityInfo）。
- Light の Type によって項目（Range、Spot Angle など）が変わるのは `visibleIf` で出す（FR-INS-03）。単位の切り替えは「確認したいこと」の 2。
- `Tests/Editor.UiTests/` と FlaUI は、03 で UI 自動化を最初に使う要件で作る。まだ無ければここで作る（FlaUI は [libraries](../../rules/libraries.md) の手順で `Directory.Packages.props` と一覧に足す。`RunTests.bat` に入れ、対話のデスクトップが無いときは理由付きの SKIP にする。[40_検証](../../仕様書/品質/40_検証.md) §3.2）。

### 手順

1. Light、Camera、Mesh Renderer の構造体と型情報の登録を作る（「確認したいこと」の 1 が決まってから）。既定値の一致のテスト（FR-EDT-02 の `SchemaWriterTests`）が、この 3 つでも通ることを確かめる。
2. `EulerAngles` のテストを先に書き（下の 1）、実装する。
3. `TransformEditorViewModel` と、Light、Camera を編集して Undo するテストを先に書き（下の 2、3）、実装する。
4. `TransformEditor.xaml` と `LayerMaskFieldViewModel` を作る。
5. UI テストを書く（下の 4）。テスト用のエンティティの作り方は「確認したいこと」の 3。
6. `Tests\RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Inspector/BasicComponentsEditTests.cs
public class BasicComponentsEditTests
{
    [Theory]  // 1
    [InlineData(50f, -30f, 0f)]
    [InlineData(0f, 90f, 0f)]
    [InlineData(10f, 20f, 30f)]
    public void Euler_angles_round_trip_through_the_quaternion_in_ZXY_order(float x, float y, float z)
    {
        var q = EulerAngles.ToQuaternion(new Vector3(x, y, z));
        var back = EulerAngles.FromQuaternion(q);
        Assert.Equal(x, back.X, 1e-4f);
        Assert.Equal(y, back.Y, 1e-4f);
        Assert.Equal(z, back.Z, 1e-4f);
    }

    [Fact]   // 2
    public void Editing_transform_position_is_one_undo_step()
    {
        var (scene, entity, undo, inspector) = InspectorFixture.SelectNew("Directional Light");
        inspector.Transform!.Position.Y.Commit(3.0f);
        Assert.Equal(3.0f, scene.GetTransform(entity).Position.Y);
        undo.Undo();
        Assert.Equal(0.0f, scene.GetTransform(entity).Position.Y);
    }

    [Theory]  // 3
    [InlineData("Light", "intensity")]
    [InlineData("Camera", "fieldOfView")]   // フィールド名は「確認したいこと」の 1 で決める
    public void Editing_a_light_or_camera_field_can_be_undone(string component, string field) { }
}

// Tests/Editor.UiTests/Inspector/BasicComponentsTests.cs（4。受け入れ条件 2）
public class BasicComponentsTests : IClassFixture<EditorAppFixture>
{
    [Fact]
    public void Inspector_shows_transform_and_light_items_in_the_S03_order()
    {
        var inspector = this.app.SelectEntityAndGetInspector("Directional Light");
        Assert.Equal(["Transform", "Light"], inspector.ComponentHeaders());
        Assert.Equal(["Position", "Rotation", "Scale"], inspector.RowLabels("Transform"));
        Assert.Equal(["Type", "Color", "Intensity", "Shadows"], inspector.RowLabels("Light"));
        Assert.Equal(["X", "Y", "Z"], inspector.AxisLabels("Transform", "Position"));
    }
    // Camera と Mesh Renderer は、「確認したいこと」の 1 で並びが決まってから足す
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Transform / Light / Camera の編集と Undo | `BasicComponentsEditTests`（xUnit） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 2. S-03 の並びと名前（UI 自動化） | `BasicComponentsTests`（FlaUI。L2） | `Build/test-results.txt` の UI 自動化の行。デスクトップが無くて SKIP のときは、その理由の行 |
| 既定値（FR-INS-03 の条件を 3 つの型にも） | FR-EDT-02 の `SchemaWriterTests` | `Build/test-log.txt` |

### 実装で確かめること

- クォータニオンから戻したオイラー角が、入力と違う組（例: X が 180 を超える）に化けないか。化けるなら、Unity と同じく最後に入力したオイラー角をエディタ側で覚えて表示に使うかを報告する（保存はクォータニオン）。
- FlaUI で、WPF の Expander の中の行のラベルを、並び順どおりに取れるか（AutomationId の付け方は「確認したいこと」の 4）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **Camera と Mesh Renderer の項目と並び、Light の項目の範囲。** 受け入れ条件は「S-03 の並びと名前」だが、S-03 の図には Transform と Light（Type、Color、Intensity、Shadows）しか無い。仕様書が決めているのは Camera の Volume Mask だけ。案: 03 では、Light は S-03 の 4 項目（Shadows の値は Unity の No Shadows / Hard Shadows / Soft Shadows）。Camera は Unity の名前で Projection、Field of View、Clipping Planes（Near、Far）と Volume Mask。Mesh Renderer は Materials（アセット参照なので、表示は FR-PRJ-05 のあと）。それぞれの機能を作るときに足す。
2. **Light の Intensity の単位を、Type で切り替える方法。** 型情報の `meta.unit` は 1 つの文字列。案: Type ごとに単位の表（Directional = lux、Point / Spot = lm。D-CNV-04 の cd を選ぶ場面は、Light の機能を作るときに決める）をエディタに持ち、Light の Inspector だけ単位を差し替える。または、型情報の `unit` に Type ごとの値を持たせる。
3. **UI テストで使うエンティティの作り方。** 作成メニュー（FR-HIE-03）もシーンの読み込み（FR-EDT-09）も 05 で作るので、03 では Editor.exe の中にエンティティを作る手段が無い。案: テスト専用の起動引数（例: `--test-scene <JSON>`）で、FR-ECS-06 の JSON を読ませる。
4. **AutomationId の付け方。** 03 のほかの要件の UI テストとそろえる。案: `Inspector.<コンポーネントの型名>.<フィールド名>`（ヘッダは `Inspector.<型名>.Header`）。

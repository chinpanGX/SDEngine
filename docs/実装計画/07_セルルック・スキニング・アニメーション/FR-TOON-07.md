# FR-TOON-07 MToon マテリアルの Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 の S-11 の図と表）、Q-TOON-03（UV アニメーションは後回し）、D-EDT-13、D-TST-06、D-PH-10（FlaUI）、D-ENG-52（`Runtime/EditorLink/`）、D-ENG-59、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は「Material（Lit）の Inspector」（FR-INS-08。06）の作業の計画、「全編集操作の Undo / Redo」（FR-EDT-08）、「GUID と .meta」（FR-PRJ-05）に合わせた。

### 受け入れ条件（仕様書のまま）

(1) ViewModel テスト（C#、L1）: 下の S-11 の表の全項目が ViewModel に並び、既定値が表の値になる。値を変えると、ランタイムへの変更のメッセージが 1 件出て、Undo で元の値に戻る。(2) UI 自動化（FlaUI、L2。D-PH-10。範囲は [40_検証](../../仕様書/品質/40_検証.md)）で、S-11 の表の全項目が画面に並ぶ。画素の見た目は判定しない（01 の「S-11 と同じ見た目（L3）」は、この 2 つに替えた）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Inspector/Material/MToonMaterialProperties.cs` | `SDEngine.Editor.Core.Inspector.Material.MToonMaterialProperties` | S-11 の表の行（表示名、`VRMC_materials_mtoon` 1.0 の項目名、型、既定値、折りたたみ）の一覧。UV Animation の行を除く。ViewModel とテストの期待値が同じ表を使わないよう、テストは期待値を別に持つ |
| Editor.Core | `Inspector/Material/MToonMaterialInspectorViewModel.cs` | `MToonMaterialInspectorViewModel` | S-11 の全項目を、Rendering / Lighting / Global Illumination / Emission / Rim / Outline の折りたたみに並べる。UV Animation の折りたたみは見出しだけで中身を出さない（Q-TOON-03）。既定値は表の値（`.meta` の上書きが無ければ、VRM に書かれた値。書かれていなければ表の既定値）。値の変更は `SetMaterialPropertyCommand`（FR-INS-08）で Undo に積み、ランタイムへ送る |
| Editor.Core | `Assets/VrmMaterialOverrides.cs` | `VrmMaterialOverrides` | 編集した MToon の値を、VRM の `.meta` にマテリアルごとの上書きの値として持つ（決めたことの 1）。保存の操作のときに書く（`SaveService`。FR-EDT-09。[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4 の「Profile をファイルに書く時期」と同じ扱い）。`.vrm` は書き換えない。`.meta` の中の形は決めたこと 3 |
| Editor.Core | Inspector の切り替え（FR-INS-08 で足したものに足す） | — | Project で VRM のマテリアルのサブアセットを選んだときと、Mesh Renderer / Skinned Mesh Renderer の Materials の欄から開いたときに、`MToonMaterialInspectorViewModel` を出す |
| Asset | `Asset/Vrm/VrmImporter.cpp`（足す） | — | 読み込むとき、`.meta` のマテリアルごとの上書きの値を `MToonMaterialDesc` に当てる |
| Editor | `Editor/Inspector/Material/MToonMaterialInspectorView.xaml` | — | S-11 の並びの画面。AutomationId は `Inspector.MToon.<行の名前>`（FR-INS-08 の `Inspector.Material.<行の名前>` と同じ付け方）。UV Animation の折りたたみは「(later)」で、中身を出さない |
| EditorLink | `Runtime/EditorLink/` のメッセージの適用（足す） | — | MToon の値の変更を受け、`MToonMaterialGpu`（FR-TOON-02）を更新する（D-ENG-52）。受け方は、Material の送り方（FR-INS-08 の決めたこと 3。`DocPatch` と `DocSet`）と同じにする。`DocPatch` の `guid` は VRM のアセット、`path` は `vrmMaterialOverrides` の中の経路（決めたこと 3） |
| テスト | `Tests/Editor.Tests/Inspector/MToonMaterialInspectorViewModelTests.cs` | — | 下のテストコード 1 |
| テスト | `Tests/Editor.Tests/Assets/VrmMaterialOverridesTests.cs` | — | 下のテストコード 2 |
| テスト | `Tests/Runtime.Tests/Asset/VrmMaterialOverrideTests.cpp` | — | `.meta` の上書きの値が `MToonMaterialDesc` に当たる（C# の書いた `.meta` の見本を `Tests/Data/Toon/` に置いて読む。D-TST-09） |
| テスト | `Tests/Editor.UiTests/Inspector/MToonMaterialInspectorUiTests.cs` | — | 下のテストコード 3 |

- 項目名と既定値は `VRMC_materials_mtoon` 1.0 の仕様にそろえる（§4 の表）。
- 「S-11 の表の全項目」は、UV Animation の行（後回し。Q-TOON-03）を除いて数える。UV Animation は折りたたみの見出しだけがあることを確かめる（決めたことの 2）。
- `.vrm` は配布されたままのバイト列を変えない（[43_資材](../../仕様書/キャラクター/43_資材.md) §3.1 の `.gitattributes` の注）。
- テクスチャの欄（Lit Color、Shade Color などの `(o)`）は、アセット参照フィールド（FR-INS-07）を使う。

### 手順

1. `MToonMaterialProperties` と、ViewModel のテスト（下の 1）を先に書き、失敗を確かめる。
2. `MToonMaterialInspectorViewModel` を作り、テスト 1 を通す。
3. `VrmMaterialOverrides` と、その往復のテスト（下の 2）を作る。`SaveService` に、上書きのある VRM の `.meta` を書く処理を足す。
4. C++ の `VrmImporter` に上書きの適用を足し、`VrmMaterialOverrideTests` を通す。
5. EditorLink に MToon の値の変更の適用を足す。
6. `MToonMaterialInspectorView.xaml` を作り、UI 自動化のテスト（下の 3）を通す。
7. `RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Inspector/MToonMaterialInspectorViewModelTests.cs（受け入れ条件 (1)。L1）
public class MToonMaterialInspectorViewModelTests
{
    // S-11 の表（UV Animation の行を除く）を、表示名と既定値の組で写した期待値
    private static readonly (string Label, object Default)[] S11 =
    [
        ("Alpha Mode", "Opaque"), ("Cutoff", 0.5f), ("Double Sided", false),
        ("Transparent ZWrite", false), ("Render Queue Offset", 0),
        ("Shade Color", new Color(0, 0, 0)), ("Shading Shift", 0.0f), ("Shading Toony", 0.9f),
        ("GI Equalization", 0.9f), ("MatCap", new Color(1, 1, 1)), ("Parametric Rim Color", new Color(0, 0, 0)),
        ("Rim Fresnel Power", 5.0f), ("Rim Lift", 0.0f), ("Rim Lighting Mix", 1.0f),
        ("Outline Width Mode", "None"), ("Outline Width", 0.0f), ("Outline Color", new Color(0, 0, 0)), ("Outline Lighting Mix", 1.0f),
        // 既定値が「—」の行（Lit Color、Normal Map、Emission、Rim Multiply Texture）は、行があることだけを確かめる
    ];

    [Fact]
    public void Every_S11_row_is_listed_with_its_default()
    {
        var inspector = MToonFixture.InspectorForMaterialWithoutExtensionFields();  // 拡張の項目を省いた最小の VRM
        foreach (var (label, value) in S11)
        {
            Assert.Equal(value, inspector.Row(label).Value);
        }
        Assert.True(inspector.Group("UV Animation").IsHeaderOnly);
    }

    [Fact]
    public void Changing_a_value_sends_one_message_and_undo_restores_it()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var undo = new UndoStack();
        var inspector = MToonFixture.Inspector(channel, undo);
        inspector.Row("Shading Toony").Value = 0.5f;
        Assert.Single(channel.SentSince(inspector.Opened));  // ランタイムへの変更のメッセージが 1 件
        undo.Undo();
        Assert.Equal(0.9f, inspector.Row("Shading Toony").Value);
    }
}

// Tests/Editor.Tests/Assets/VrmMaterialOverridesTests.cs（決めたことの 1）
[Fact]
public void Overrides_are_written_to_the_meta_and_read_back_and_the_vrm_is_unchanged()
{
    // 値を変えて保存 → .meta に上書きが書かれ、読み直すと同じ値。.vrm のバイト列は保存の前後で同じ
}
```

```csharp
// Tests/Editor.UiTests/Inspector/MToonMaterialInspectorUiTests.cs（受け入れ条件 (2)。L2）
[UiFact]
public void S11_rows_exist_in_order_with_their_names()
{
    using var app = EditorApp.Launch(testScene: "Tests/Scenes/test_toon_upper_body.scene");
    app.Project.Select("Assets/Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm", subAsset: 0);
    Assert.Equal(S11Expected.Labels, app.Inspector.RowLabels());  // UV Animation の行は含めない。Outline の行は表の表示名（決めたこと 5）
    Assert.True(app.Inspector.HasGroupHeader("UV Animation"));    // 見出しだけ
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) 全項目が ViewModel に並び、既定値が表の値。変更でメッセージ 1 件、Undo で戻る | xUnit の ViewModel テスト（L1）。S-11 の表（UV Animation の行を除く）を期待値の一覧としてテストに持つ | `Build/test-results.txt` の「L1 C# unit tests (xUnit)」の行 |
| (2) S-11 の表の全項目が画面に並ぶ | `Tests/Editor.UiTests/` の FlaUI のテスト（L2）で、VRM のマテリアルを選び、項目の名前を照らし合わせる。UV Animation は折りたたみの見出しだけを確かめる。画素は比べない | `Build/test-results.txt` の UI 自動化の行 |
| （補助）`.meta` の上書きの往復とランタイムでの適用 | `VrmMaterialOverridesTests`（L1）、`VrmMaterialOverrideTests`（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- VRM 1.0 の読み込み（FR-TOON-01）、MToon のシェーディング（FR-TOON-02）
- コンポーネントの折りたたみヘッダと行（FR-INS-02）、アセット参照フィールドの割り当て（FR-INS-07。テクスチャの欄）、Material（Lit）の Inspector（FR-INS-08。`SetMaterialPropertyCommand` と Material の送り方）
- GUID と .meta（FR-PRJ-05）
- 全編集操作の Undo / Redo（FR-EDT-08）、シーンの保存と読み込み（FR-EDT-09。保存の操作）

### 実装で確かめること

- Project で VRM のマテリアルのサブアセットを選べるか（「Project のフォルダツリーとアセット一覧」FR-PRJ-01 がサブアセットを並べているか）。並べていなければ、Mesh Renderer の Materials の欄から開く道筋だけで UI 自動化のテストを書き、報告する。
- S-11 の図の「Lit Color」の色の欄（`baseColorFactor`）と、テクスチャの欄が 1 行に並ぶ形が、FR-INS-08 の Base Map の行の作りをそのまま使えるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 編集した MToon の値は、`.vrm` を書き換えず、VRM の `.meta` にマテリアルごとの上書きの値として保存する（保存の操作のときに書く。25_Inspector §3.4 と同じ扱い）。
2. UV Animation の行は、ViewModel と画面の照らし合わせから外し、折りたたみの見出しだけがあることを確かめる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: VRM の `.meta` の ModelImporter の下に `vrmMaterialOverrides` の並びを置く。項目は `materialIndex`（glTF の `materials` の順の番号）と `values`（変えた項目だけ。キーは `VRMC_materials_mtoon` の項目名、値は D-ENG-61 (1) の書き方）。読むのは `VrmImporter`（FR-TOON-01）で、`MToonMaterialDesc` に当てる関数 `ApplyVrmMaterialOverrides()` を 1 つ置く。Unity の `externalObjects` でマテリアルを外部のファイルに取り出す案は、MToon を書ける Material のファイルが要るので採らない。形は、この要件を作るときに [26_Project](../../仕様書/エディタ/26_Project.md) の `.meta` の節に足す（仕様書を先に直す）。理由: `.vrm` も Material のファイルも増やさず、項目を足すときもキーを 1 つ増やすだけで済む。
4. 自己解決（D-PH-31）: Shader の行は、FR-INS-08 の決めたこと 4 と同じくドロップダウンで、選択肢は `MaterialInspectorRegistry` から作る。この要件で MToon を登録する。VRM の中のマテリアル（`.vrm` に入っているもの）は、選択肢を MToon の 1 つにして行を変えられなくする（`VRMC_materials_mtoon` の仕様の外に出ない）。`.mat` のマテリアルは、Lit と MToon を選べる（FR-INS-08 の決めたこと 4 の流れ）。理由: 対応表と「VRM の中のマテリアルは固定」の判定の 1 か所だけで、あとから VRM のマテリアルの切り替えを許す形にも変えられる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

5. Outline の 4 つの行の表示名は、S-11 の表の表示名 Outline Width Mode、Outline Width、Outline Color、Outline Lighting Mix にする（図の Width Mode、Width、Color、Lighting Mix は古い書き方で、仕様書の図を表に合わせて直した）。ViewModel テストの期待値、UI 自動化のテストの期待値（`S11Expected.Labels`）、AutomationId（`Inspector.MToon.OutlineWidthMode` など）も同じ名前にする。理由: 表が `VRMC_materials_mtoon` の項目名（outlineWidthMode など）に合い、Rim の行（Rim Fresnel Power、Rim Lift）と同じく頭に項目の名前が付くので、`Row(label)` で引く名前と AutomationId が折りたたみをまたいで重ならない。

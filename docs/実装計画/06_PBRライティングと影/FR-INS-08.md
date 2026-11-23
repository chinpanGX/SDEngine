# FR-INS-08 Material（Lit）の Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、§3.4 の「Profile をファイルに書く時期」（Material も同じ）、§4 の S-09 とその注）、[26_Project](../../仕様書/エディタ/26_Project.md) §3.5（Material のファイル）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)（ドキュメントを書くのはエディタだけ、Material はドキュメントの 1 つ）、D-RND-03（Lit マテリアルの入力）、D-CNV-05（Smoothness）、D-PH-14（アセットの新規作成はこのあと）、D-ENG-52、D-TST-09、D-ENG-59、D-ENG-60、D-ENG-61（YAML の値の書き方）、D-EDT-19（`--select`）、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は 03 の作業の計画（`VolumeProfileDocument`、`VolumeProfileSerializer`、`DirtyAssetTracker`、`MetaFile`、`AssetReferenceFieldViewModel`、`UndoStack`、`SetFieldsCommand`、`EditorApp`）に合わせた。

### 受け入れ条件（仕様書のまま）

UI 自動化（FlaUI）: S-09 の要素が、この仕様書の S-09 の並びと名前で存在する（画素は判定しない）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Assets/MaterialDocument.cs` | `SDEngine.Editor.Core.Assets.MaterialDocument` | メモリ上の Material。名前、シェーダの参照（内蔵の Lit の固定 GUID。FR-RND-01 で `BuiltinAssets` に足したものの C# の生成物）、`m_TexEnvs` / `m_Floats` / `m_Colors` のプロパティを URP の Lit のプロパティ名で持つ。知らないプロパティも保持して書き戻す（FR-VOL-02 の `VolumeProfileDocument` と同じ考え方）。編集で未保存マーク（*）を付け、`DirtyAssetTracker`（FR-VOL-02）に載る |
| Editor.Core | `Assets/MaterialSerializer.cs` | `MaterialSerializer` | `.mat` の YAML の読み書き（VYaml。D-ENG-15、D-ENG-59）。`--- !u!21 &2100000` の `m_Name`、`m_Shader`（`{fileID, guid, type}`）、`m_SavedProperties`（D-ENG-60）。値の書き方は D-ENG-61 (1)（色は `{r, g, b, a}`、bool は 0 / 1、enum は整数）。保存は保存の操作（Ctrl+S）のときに、シーンと一緒に書く（§3.4） |
| Editor.Core | `Inspector/Material/LitMaterialInspectorViewModel.cs` | `SDEngine.Editor.Core.Inspector.Material.LitMaterialInspectorViewModel` | S-09 の項目を並べる: ヘッダ（名前と「(Material)」）、Shader、Surface Options（Surface Type、Alpha Clipping、Double Sided）、Surface Inputs（Base Map、Metallic Map、Smoothness、Normal Map、Occlusion Map、Emission）。Alpha Clipping が有効のときだけ Threshold の行を出す（`visibleIf`。§3.4。URP と同じ）。テクスチャの欄はアセット参照のフィールド（FR-INS-07 の `AssetReferenceFieldViewModel`、`assetType` は Texture2D）、数値と色は FR-INS-03 の部品を使う |
| Editor.Core | `Inspector/Material/LitMaterialProperties.cs` | `LitMaterialProperties` | S-09 の行と URP の Lit のプロパティ名の対応表（Base Map → `_BaseMap` と `_BaseColor`、Metallic Map → `_MetallicGlossMap` と `_Metallic`、Smoothness → `_Smoothness`、Normal Map → `_BumpMap` と `_BumpScale`、Occlusion Map → `_OcclusionMap` と `_OcclusionStrength`、Emission → `_EmissionColor` と `_EmissionMap`、Surface Type → `_Surface`、Alpha Clipping → `_AlphaClip`、Threshold → `_Cutoff`、Double Sided → `_Cull`）。行の範囲（Metallic と Smoothness は 0〜1）と既定値（URP の Lit と同じ）も持つ |
| Editor.Core | `Commands/SetMaterialPropertyCommand.cs` | `SetMaterialPropertyCommand` | 1 つの Material の 1 つ以上のプロパティを前の値から新しい値へ変える。Undo できる（FR-EDT-08）。スライダーのドラッグは `UndoTransaction` で 1 回にまとめる（D-EDT-10） |
| Editor.Core | Inspector の切り替え（FR-INS-01 の Inspector の入口に足す） | — | Project で Material（`.mat`）を選んだとき（FR-EDT-10 の選択の共有）と、Mesh Renderer の Materials の欄から開いたときに、同じ `LitMaterialInspectorViewModel` を出す |
| Editor | `Inspector/Material/LitMaterialInspectorView.xaml` | — | S-09 の並びの画面。AutomationId は `Inspector.Material.<行の名前>`（例: `Inspector.Material.SurfaceType`）。Threshold の行も AutomationId を付ける（UI 自動化の対象からは外す） |
| EditorLink | `Runtime/EditorLink/` のメッセージの適用（足す） | — | Material の変更を受け、`MaterialCache`（FR-RND-01）の `LitMaterialGpu` を作り直す（D-ENG-52）。受けるのは `DocPatch` と `DocSet`（決めたこと 3） |
| Editor | 起動の引数（`EditorLaunchOptions` に足す） | `--select-asset <パス>` | UI テスト用。起動したら、リポジトリからの相対パスのアセットを、Project で選んだときと同じく選択の共有（FR-EDT-10）に載せ、Inspector に出す。GUID は横の `.meta` から読む。`Assets/` の外（`Tests/Data/`）のファイルも受ける（Project の一覧には出ない）。決めたこと 5 |
| UI テスト | `Tests/Editor.UiTests/Common/EditorApp.cs`（足す） | `EditorApp.Launch(testScene, select, selectAsset)` | `--select-asset` を付けて Editor.exe を起動する（FR-INS-05 で足した `select` と同じ形） |
| テストデータ | `Tests/Data/Inspector/Floor_Lit.mat`、`.meta` | — | UI テストで選ぶ Material（S-09 の図と同じ名前と値）。`.meta` は `NativeFormatImporter`（D-ENG-59）。アセットの新規作成（FR-PRJ-04）はこのあとに作るので、テストではファイルを置いて使う（D-TST-09）。選び方は `--select-asset`（決めたこと 5） |
| テスト | `Tests/Editor.Tests/Assets/MaterialSerializerTests.cs` | — | 往復の完全一致（メモリ上の値と、書いたファイルのバイト列）。知らないプロパティの書き戻し。FR-RND-01 の `Tests/Data/Material/known_lit.mat` を読み、C++ の `MaterialLoaderTests` と同じ値になる |
| テスト | `Tests/Editor.Tests/Inspector/LitMaterialInspectorViewModelTests.cs` | — | 行の並び、Alpha Clipping で Threshold の行が出ること、値の変更で Undo に 1 つ積まれ、未保存マークが付き、Undo で戻ること |
| テスト | `Tests/Editor.UiTests/Inspector/LitMaterialInspectorUiTests.cs` | — | 受け入れ条件。S-09 の要素の並びと名前を FlaUI で確かめる（L2）。Threshold は図に無いので照らし合わせない |

- 項目名は URP の Lit にそろえる（§4 の S-09 の注）。
- Surface Type が Transparent のマテリアルは、透明パス（FR-RND-03）で Premultiplied Alpha で描く（D-RND-04）。
- Material のファイルを書くのはエディタだけ（21_通信と同期 の「ドキュメントとファイルを書くのはエディタだけ」）。ランタイムは書かない。

### 手順

1. `MaterialDocument` と `MaterialSerializer` を作る。往復のテストを先に書く（下の 1）。`DirtyAssetTracker` に Material を足し、保存の操作で書く。
2. `LitMaterialProperties` と `SetMaterialPropertyCommand` を作る。
3. `LitMaterialInspectorViewModel` を作る。テストを先に書く（下の 2）。
4. `LitMaterialInspectorView.xaml` を作り、Project での選択と Mesh Renderer の Materials の欄から開けるようにする。
5. ランタイムへの変更の送り方（決めたこと 3 の `DocPatch` と `DocSet`）を足し、`MaterialCache` の作り直しを EditorLink に足す。
6. Editor.exe に `--select-asset` を足し、`EditorApp.Launch` に `selectAsset` を足す（決めたこと 5）。`Tests/Data/Inspector/Floor_Lit.mat` と `.meta` を置き、UI テストを書く（下の 3）。

### テストコード

```csharp
// Tests/Editor.Tests/Assets/MaterialSerializerTests.cs
[Fact]
public void Material_round_trips_byte_for_byte()
{
    var material = MaterialDocument.CreateLit("Floor_Lit");
    material.SetFloat("_Smoothness", 0.75f);
    material.SetColor("_BaseColor", new Color(0.8f, 0.4f, 0.2f, 1f));
    var yaml = MaterialSerializer.Write(material);
    var reloaded = MaterialSerializer.Read(yaml);
    Assert.Equal(material, reloaded);
    Assert.Equal(yaml, MaterialSerializer.Write(reloaded));
}

[Fact]
public void Reads_the_same_values_as_the_runtime_loader()
{
    var material = MaterialSerializer.Read(RepoFile.Read("Tests/Data/Material/known_lit.mat"));
    Assert.Equal(1.0f, material.GetFloat("_Metallic"));     // C++ の MaterialLoaderTests と同じ期待
    Assert.Equal(0.25f, material.GetFloat("_Smoothness"));
}

// Tests/Editor.Tests/Inspector/LitMaterialInspectorViewModelTests.cs
[Fact]
public void Rows_follow_the_S09_order()
{
    var inspector = new LitMaterialInspectorViewModel(MaterialDocument.CreateLit("Floor_Lit"), new UndoStack(), new FakeRuntimeChannel());
    Assert.Equal(
        ["Shader", "Surface Type", "Alpha Clipping", "Double Sided", "Base Map", "Metallic Map", "Smoothness", "Normal Map", "Occlusion Map", "Emission"],
        inspector.VisibleRows.Select(row => row.Label));
}

[Fact]
public void Threshold_row_appears_only_with_alpha_clipping() { /* Alpha Clipping を有効にすると Alpha Clipping の次に Threshold が出る */ }

[Fact]
public void Changing_smoothness_pushes_one_undo_and_marks_the_material_dirty()
{
    // Smoothness を 0.5 → 0.8。UndoStack に 1 つ積まれ、IsDirty。Undo で 0.5 に戻る
}
```

```csharp
// Tests/Editor.UiTests/Inspector/LitMaterialInspectorUiTests.cs（受け入れ条件）
[UiFact]
public void S09_elements_exist_in_order_with_their_names()
{
    using var app = EditorApp.Launch(testScene: "Tests/Scenes/inspector_basic.scene",
                                     selectAsset: "Tests/Data/Inspector/Floor_Lit.mat");  // --select-asset（決めたこと 5）
    var labels = app.Inspector.RowLabels();
    Assert.Equal(S09.ExpectedLabels, labels);                   // Threshold は含めない（決めたこと 2）
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| S-09 の要素が並びと名前で存在する | `LitMaterialInspectorUiTests`（FlaUI。L2）。テストデータの Material を選び、仕様書 §4 の S-09 の要素の名前と並びを順に照らし合わせる。画素は比べない。デスクトップが無ければ理由付きの SKIP | `Build/test-results.txt` の UI 自動化の行 |
| （補助）値の変更と Undo、Threshold の行 | `LitMaterialInspectorViewModelTests`（L1） | `Build/test-results.txt` の該当行 |
| （補助）`.mat` の往復とランタイムとの一致 | `MaterialSerializerTests`（L1）と、FR-RND-01 の `MaterialLoaderTests` | `Build/test-results.txt` の該当行 |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01。`LitMaterialGpu`、`MaterialCache`、`MaterialLoader`、内蔵の Lit の固定 GUID）
- コンポーネントの折りたたみヘッダと行（FR-INS-02）、型情報からの自動表示（FR-INS-03）
- GUID と .meta（FR-PRJ-05）、アセット参照フィールドの割り当て（FR-INS-07）
- 全編集操作の Undo / Redo（FR-EDT-08）、Volume Profile の保存と読み込み（FR-VOL-02 の `DirtyAssetTracker`）
- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、選択の共有（FR-EDT-10）

### 実装で確かめること

- S-09 のヘッダ（`Floor_Lit (Material)`）と Shader の行を、UI 自動化の「要素」に数えるか（Volume の Inspector（FR-INS-06）の UI テストと同じ数え方にそろえる）。
- URP の Lit のプロパティの既定値（`_Smoothness` 0.5、`_BumpScale` 1、`_OcclusionStrength` 1 など）を、Unity のファイルで確かめる（手順は決めたこと 6）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 照らし合わせるのは、仕様書 §4 の S-09。受け入れ条件の文を「この仕様書の S-09」に直す（FR-INS-09 の書き方と同じ。仕様書は直してある）。
2. Alpha Clipping が有効のときだけ Threshold の行を出す（`visibleIf`。URP と同じ）。図に無い要素なので、UI 自動化の対象から外す。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 決まっていた（根拠: 21_通信と同期 §3.4 はメッセージの一覧を notes C §3 の一覧から始めると書き、その「ドキュメントの命令」に `DocSet` と `DocPatch` がある。D-ENG-59 (E)）: Material の 1 つの値の変更は `DocPatch{guid, path, value}` で送る（`path` は `SetFields` と同じ `a.b` の経路。例: `m_SavedProperties.m_Floats._Metallic`）。丸ごと置き換えるとき（Undo で複数の値が戻るときなど）は `DocSet{guid, kind, body}` で送り、`body` はファイルと同じ YAML の文字列にする（D-ENG-59 (E) の「ランタイムが読む形を 1 つにする」）。全体送りは今までどおり `SyncDoc`。Volume Profile の編集（FR-INS-06）も同じ命令で送る。
4. 自己解決（D-PH-31）: Shader の行はドロップダウンにし、選択肢は内蔵のシェーダと Inspector の対応表（`MaterialInspectorRegistry`。シェーダの固定 GUID から Inspector の ViewModel を作る関数を引く）から作る。この要件で登録するのは Lit だけなので、選択肢は Lit の 1 つになる。MToon の Inspector（S-11）を作る要件で MToon を登録すると、選んだときに `m_Shader` を変える Undo できるコマンドを積み、Inspector を MToon のものに替える（`m_SavedProperties` は Unity と同じく消さずに残す）。理由: 対応表に 1 行足すだけでシェーダを増やせ、Lit の Inspector のコードを変えずに済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

5. UI テストで `Tests/Data/Inspector/Floor_Lit.mat` を選ぶ手段は、Editor.exe の起動の引数 `--select-asset <リポジトリからの相対パス>` を足して選ぶ（一時の `Assets/` にコピーする案は採らない）。起動時に、そのアセットを Project で選んだときと同じく選択の共有（FR-EDT-10）に載せ、Inspector に出す（GUID は横の `.meta` から読む。`Assets/` の外のファイルも受け、Project の一覧には出さない）。エンティティを選ぶ `--select`（D-EDT-19）と同じく、テストの準備を起動時に済ませる UI テスト用の引数で、作るときに [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §3.4 の Editor.exe の引数に足す。MToon の Inspector（FR-TOON-07）など、あとの Material の UI テストも同じ引数を使える。理由: 一時のプロジェクトを作るには、Project の根を替える引数とファイルのコピーと後片付けが要るが、この案は引数 1 つで済み、D-EDT-19 と同じ形になる。
6. 「Unity のファイルで確かめる」の手順は、固定露出と暫定トーンマップ（FR-RND-02）の決めたこと 5 に従う（docs に書いてある名前と値を正とし、無いものはこの PC の Unity 6000.6.10f1 のインストール先のファイルを読んで確かめ、確かめられないときは docs の値で進めて報告に書く）。URP の Lit の既定値は `BuiltInPackages/com.unity.render-pipelines.universal/Shaders/Lit.shader` で確かめる。

# FR-PRJ-04 アセットの新規作成

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節の「ランタイム停止中の Project」「アセットの本体の形式」「Material のファイル」、S-06 の `+ Create`）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2、[41_非機能](../../仕様書/品質/41_非機能.md) の NFR-05（アセットの作成は Undo の範囲の外）、D-PH-14（Material（Lit）の Inspector（FR-INS-08）のあとに置く）、決定記録（D-ENG-59、D-ENG-60、D-ENG-61、D-EDT-18 (5)）、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は 03 の作業の計画（`ProjectViewModel`、`AssetItemViewModel`、`AssetTypeResolver`、`IAssetFileSystem`、`MetaFile`、`AssetDatabase`、`SceneSerializer`、`VolumeProfileSerializer`、`SelectionService`）と FR-INS-08（`MaterialDocument`、`MaterialSerializer`）に合わせた。

### 受け入れ条件（仕様書のまま）

作った直後に Inspector で編集できる。ViewModel と統合のテスト: Create の直後に、(a) 作ったアセットが選択され、(b) Inspector の ViewModel にそのアセットのプロパティが並び、(c) プロパティを 1 つ変えて保存し、読み込み直して値が完全一致する。Scene は Inspector に名前とパスだけを出す（編集するプロパティを持たない）ので、(b)、(c) は Volume Profile と Material で確かめ、Scene は (a) と作ったファイルの中身（Main Camera と Directional Light）を確かめる（D-EDT-18）

### 作るファイルとクラス

作るのは Scene（`.scene`）、Volume Profile（`.volumeprofile`）、Material（`.mat`。D-ENG-60）の 3 種。中身はどれも Unity と同じ YAML（D-ENG-59）。右クリック > Create と、Project の `+ Create` から出す。ファイルはエディタが書くので、ランタイムが止まっていても作れる（3.5 節、U-12）。このまとまりの位置（D-PH-14）では、Volume の Inspector（FR-INS-06）、Material（Lit）の Inspector（FR-INS-08）、GUID と .meta（FR-PRJ-05）がそろっているので、3 種とも、作るときに `.meta` も書き、作った直後に Inspector で編集できる。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Assets/AssetFactory.cs` | `SDEngine.Editor.Core.Assets.AssetFactory` | `Create(kind, folder, name)` で、種類ごとの初期の中身と `.meta` を `IAssetFileSystem`（FR-PRJ-01）に書き、作ったファイルのパスと GUID を返す。中身は既存の書き手で作る: Scene は `SceneSerializer`（FR-EDT-09）、Volume Profile は `VolumeProfileSerializer`（FR-VOL-02）、Material は `MaterialSerializer`（FR-INS-08）。`.meta` は `MetaFile`（FR-PRJ-05）で、Scene は `DefaultImporter`、Volume Profile と Material は `NativeFormatImporter`（`mainObjectFileID` は 11400000 と 2100000）。書いたあとに `AssetDatabase` に載せる |
| Editor.Core | `Assets/NewAssetTemplates.cs` | `NewAssetTemplates.Scene()`、`VolumeProfile()`、`Material()` | 初期の中身のドキュメント。Volume Profile は空（主のオブジェクト `&11400000` だけで、`components` が空）。Scene は Unity の新しいシーンと同じく Main Camera と Directional Light を持つ（GameObject とコンポーネントを別のドキュメントにする。値は決めたこと 7）。Material は Lit の既定値（`m_Shader` は内蔵の Lit の固定 GUID、`m_SavedProperties` は FR-INS-08 の `LitMaterialProperties` の既定値） |
| Editor.Core | `Project/CreateAssetViewModel.cs` | `SDEngine.Editor.Core.Project.CreateAssetViewModel` | Create のメニューの項目（Scene、Volume Profile、Material）とコマンド。初期の名前は Unity と同じ（New Scene、New Volume Profile、New Material。同じ名前があれば番号を足す。決めたこと 6）。作る先は Project で今開いているフォルダ（`ProjectViewModel.SelectedFolder`）。作ったら、そのアセットを選び（`SelectionService`。FR-EDT-10）、名前を編集できる状態（FR-PRJ-05 の `BeginRename`）にして、Inspector に出す。作成は Undo の対象にしない（NFR-05） |
| Editor.Core | Inspector の切り替え（FR-INS-01 の入口に足す） | Scene のアセットの Inspector | Scene のアセットを選んだときは、名前とパスだけを出す（D-EDT-18 (5)） |
| Editor | `Project/ProjectPanel.xaml(.cs)`（足す） | 右クリックの Create と `+ Create` | `CreateAssetViewModel` につなぐ。AutomationId は `Project.Create.Scene` などにする |
| Editor.Tests | `Project/CreateAssetViewModelTests.cs` | xUnit | (a)〜(c)、初期の名前と中身、`.meta` |
| Editor.UiTests | `Integration/CreateAssetIntegrationTests.cs` | xUnit（プロセスをまたぐ統合テスト。L2-i） | ランタイムに接続した状態で、作成 → 編集 → 保存 → 読み込みを行い、ViewModel のテストと同じ結果になる |

- Scene のアセットは、Inspector に名前とパスだけを出し、編集するプロパティを持たない（D-EDT-18）。Scene は (a) と、作ったファイルの中身（Main Camera と Directional Light）を確かめ、(b)、(c) は Volume Profile と Material で確かめる。
- 作ったファイルは、エディタが書いた変更として扱い、エディタのファイル監視（FR-PRJ-03）で二重に取り込まない（3.5 節の「エディタは、自分が書いたファイルの変更を無視する」）。

### 手順

1. `NewAssetTemplates` と `AssetFactory` を作る。テストを先に書く（下の 1、2）。テストは一時の `Assets/`（`InMemoryAssetFileSystem`。FR-PRJ-01）で行う。
2. `CreateAssetViewModel` を作り、選択、名前の編集の状態、Inspector への表示をつなぐ。テストを先に書く（下の 3、4）。
3. Scene のアセットの Inspector（名前とパスだけ）を足す。
4. Project の右クリックのメニューと `+ Create` を `CreateAssetViewModel` につなぐ。
5. 統合テスト（L2-i）を書く（下の 5）。

### テストコード

```csharp
// Tests/Editor.Tests/Project/CreateAssetViewModelTests.cs
[Theory]
[InlineData(AssetKind.Scene, "New Scene.scene", "DefaultImporter")]
[InlineData(AssetKind.VolumeProfile, "New Volume Profile.volumeprofile", "NativeFormatImporter")]
[InlineData(AssetKind.Material, "New Material.mat", "NativeFormatImporter")]
public void Create_selects_the_new_asset_and_writes_its_meta(AssetKind kind, string fileName, string importer)  // (a)
{
    var editor = TestEditor.WithEmptyAssets(folder: "Assets/Profiles");
    editor.CreateAsset.Execute(kind);
    var path = "Assets/Profiles/" + fileName;
    Assert.Equal(path, editor.Selection.SelectedAssetPath);
    Assert.True(editor.Project.IsRenaming(path));
    Assert.Equal(importer, MetaFile.Read(editor.Files.ReadText(path + ".meta")).ImporterName);
}

[Fact]
public void New_scene_has_a_main_camera_and_a_directional_light()
{
    // 作った .scene を SceneSerializer で読み、"Main Camera"（Camera、Tag MainCamera）と "Directional Light"（Light、Type Directional）がある
}

[Theory]
[InlineData(AssetKind.VolumeProfile)]
[InlineData(AssetKind.Material)]
public void Inspector_lists_the_properties_of_the_new_asset(AssetKind kind)  // (b)
{
    // VolumeProfile: VolumeProfile の Inspector の項目が空のオーバーライドの一覧と Add Override。
    // Material: LitMaterialInspectorViewModel の行が S-09 の並び（FR-INS-08 と同じ期待）
}

[Theory]
[InlineData(AssetKind.VolumeProfile)]
[InlineData(AssetKind.Material)]
public void Edit_save_and_reload_round_trips_exactly(AssetKind kind)  // (c)
{
    // Material は Smoothness を 0.5 → 0.8、VolumeProfile はダミーのオーバーライド（FR-VOL-03）を足して値を変える。
    // 保存の操作 → ファイルから読み直す → 値とファイルのバイト列が完全一致
}

[Fact]
public void Create_is_not_on_the_undo_stack()
{
    // 作ったあとの UndoStack.CanUndo が false（NFR-05 の範囲の外）
}
```

```csharp
// Tests/Editor.UiTests/Integration/CreateAssetIntegrationTests.cs（L2-i）
[IntegrationFact]
public void Create_edit_save_reload_with_the_runtime_connected()
{
    // Editor.exe とランタイムを起動して接続し、Material を作って Smoothness を変え、保存して読み直す。
    // ViewModel のテストと同じ値になり、Debug Layer のエラーと警告が 0
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 作った直後に Inspector で編集できる | 下の 2 の (b)、(c) で確かめる | 下と同じ |
| 2 (a). 作ったアセットが選択される | `CreateAssetViewModelTests`: 3 種それぞれで、Create の直後の選択がそのアセットで、名前を編集できる状態で、`.meta` ができている。Scene は作ったファイルの中身（Main Camera と Directional Light）も確かめる | `Build/test-log.txt` の xUnit の結果 |
| 2 (b). Inspector の ViewModel にプロパティが並ぶ | 同上。Volume Profile と Material で、Inspector の ViewModel の項目が、その種類の項目と一致する。Scene は、名前とパスだけが出ることを確かめる（D-EDT-18） | 同上 |
| 2 (c). 1 つ変えて保存し、読み込み直して完全一致 | 同上と統合テスト（Volume Profile と Material。Scene は編集するプロパティを持たないので対象にしない。D-EDT-18） | 同上と、`Build/test-results.txt` の統合テストの行 |
| （補助）作成は Undo に積まれない | `Create_is_not_on_the_undo_stack`（NFR-05） | `Build/test-log.txt` の xUnit の結果 |

### 先に要るもの

- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、Hierarchy・Scene View・Inspector の選択共有（FR-EDT-10）
- GUID と .meta（FR-PRJ-05。`MetaFile`、`AssetDatabase`、`BeginRename`）、シーンの保存と読み込み（FR-EDT-09）
- Volume Profile の保存と読み込み（FR-VOL-02）、Volume の Inspector（FR-INS-06）
- Material（Lit）の Inspector（FR-INS-08）
- ファイル監視とホットリロード（FR-PRJ-03。自分が書いたファイルを無視する仕組み）

### 実装で確かめること

- Volume Profile のアセットを Project で選んだときの Inspector（Volume の Inspector（FR-INS-06）はコンポーネントの CustomEditor なので、Profile 単体を出す画面がそのまま使えるか）。使えないときは、FR-INS-06 の `VolumeComponentViewModel` の一覧を Profile だけで出す形にする。
- Unity の新しいシーンの Main Camera と Directional Light の YAML（項目と値）を、Unity のファイルで確かめる（手順は決めたこと 8。新しいシーンは URP のシーンの雛形 `Basic.unity`）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Material の (b)、(c) も、この要件で確かめる。D-PH-14 でこの要件を Material（Lit）の Inspector（FR-INS-08）のあとに移したので、保留にしない。
2. 初期の名前は Unity と同じ（New Scene、New Volume Profile、New Material）で、作った直後に名前を編集できる状態にする。Volume Profile は空、Scene は Unity の新しいシーンと同じく Main Camera と Directional Light を持つ。
3. Scene のファイルの拡張子は `.scene`（シーンの保存と読み込み（FR-EDT-09）と同じ）。Material は `.mat` で、中身は D-ENG-60 の形にする。
4. アセットの作成は、Unity と同じく Undo の対象にしない。「エディタ編集の Undo 可能性」（NFR-05）の範囲から外すことを、仕様書に書く（書いてある）。
5. Scene のアセットの Inspector（D-EDT-18）: 名前とパスだけを出す。(b)、(c) は Volume Profile と Material で確かめる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

6. 自己解決（D-PH-31）: 同じフォルダに同じ名前があれば、Unity と同じく名前の後ろに「 1」「 2」…と、使われていない一番小さい番号を足す（`New Material 1.mat`）。比べるときは拡張子を含めたファイル名で、大文字と小文字を区別しない。名前の決め方は `AssetNaming.MakeUnique(folder, baseName, extension)` の 1 か所に置き、Volume の Clone（FR-INS-06）の「<元の名前> 1」と同じ形にする。理由: Unity と同じ動きで、複製などほかの作成も同じ関数を使える。
7. 自己解決（D-PH-31）: 位置と向きは Unity の新しいシーンと同じにする。Main Camera は位置 (0, 1, -10)、回転なし、Tag は MainCamera。Directional Light は位置 (0, 3, 0)、回転 (50, -30, 0)（度）、色は Unity と同じ sRGB (255, 244, 214)。Intensity は物理単位（D-CNV-04）で 100000 lux（晴れた日の太陽。FR-RND-02 の Camera の既定値（f/16、1/200 s、ISO 200。FR-RND-02 の決めたこと 4）で白く飛ばない明るさ）。値は `NewAssetTemplates.Scene()` の 1 か所に定数で置き、最後の人の確認で見た目を見て決める。理由: Unity から来た人に同じ配置で始められ、値を変えるときも 1 か所で済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

8. 「Unity のファイルで確かめる」の手順は、固定露出と暫定トーンマップ（FR-RND-02）の決めたこと 5 に従う（docs に書いてある名前と値を正とし、無いものはこの PC の Unity 6000.6.10f1 のインストール先のファイルを読んで確かめ、確かめられないときは docs の値で進めて報告に書く）。

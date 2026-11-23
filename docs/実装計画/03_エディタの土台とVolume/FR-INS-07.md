# FR-INS-07 アセット参照フィールドの割り当て

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、3.4 節）、[26_Project](../../仕様書/エディタ/26_Project.md)、決定記録（D-PH-20。FR-INS-03 と FR-INS-05 の受け入れ条件の一部をここに移した、D-EDT-19、D-ENG-59）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト（並びの要素の数、「+」、「−」と、要素の割り当てを含む。D-EDT-27）。
2. 「型情報からの自動表示」（FR-INS-03）のアセット参照の型の、型ごとに作られる ViewModel のテスト（D-PH-20）。
3. 「基本コンポーネントの Inspector 表示」（FR-INS-05）の UI 自動化（FlaUI）で、Mesh Renderer の Materials の行が S-03 の並びと名前で存在する（画素は判定しない。D-PH-20）。

（1 の括弧の中は、2026-11-23 に仕様書に足した文（D-EDT-27）。2 と 3 は D-PH-20 の文から書いた。）

要件は「アセット参照のフィールドは、ドラッグ＆ドロップと選択リストのどちらでも割り当てられる。アセット参照の並び（Mesh Renderer の Materials など）は、Unity の配列の見せ方（要素の数、要素ごとのアセット参照の欄、「+」と「−」。並べ替えは作らない）で出し、要素ごとに同じ欄で割り当てる（D-EDT-27）」。

### 作るファイルとクラス（名前と役割だけ）

型情報の参照は `{"kind":"asset","assetType":…}`（3.4 節）。型情報からの自動表示（FR-INS-03）のアセット参照の型（欄）はここで作り、その受け入れ条件もここで確かめる（D-PH-20）。値は GUID とサブアセットの fileID（`{"guid", "fileID"}`。D-CNV-09）。Volume の Profile の欄と Profile の Texture のパラメータもこの欄に替わり、GUID の参照になる（D-VOL-11）。Texture のパラメータの値をパスから GUID 参照に替えるのは、この要件で行う。C++ は `AssetRef`、ftype は `ref`、YAML は `{fileID, guid, type: 3}`（Texture 本体の fileID は 0）。前の形のパスは、ランタイムが `AssetRegistry` で GUID に引き直し、引けなければ無参照とする（D-EDT-32 (2)、D-EDT-33）。

エンティティ参照の欄（`{"kind":"entity","requires":[…]}`。25_Inspector 3.4 節）も、アセット参照の欄と一緒にこの要件で作る（FR-INS-03 の決めたことの 1 から引き継ぐ）。値はエンティティの GUID（U-04）で、Hierarchy の行のドロップと、`requires` のコンポーネントを持つエンティティの選択リストで割り当てる。

Mesh Renderer の Materials の行（S-03）の UI 自動化も、この要件の受け入れ条件で確かめる（FR-INS-05 から移した。アセット参照の欄がここでできるため。D-PH-20）。シーンのファイルの中のアセット参照は `{fileID: <ID>, guid: <GUID>, type: <2 か 3>}`（D-ENG-59 (A)）。

選択リストは Unity の Object Picker と同じく、検索欄、None、合う種類のアセットの一覧を出し、ダブルクリックで割り当てて閉じる。サブアセット（glTF の中のメッシュなど）は、親のアセットと別の行で並べる。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Project/AssetDragData.cs` | `SDEngine.Editor.Core.Project.AssetDragData` | ドラッグで運ぶ中身（アセットの GUID、サブアセットの fileID、種類）。最初に使うこの要件で作り、Project のドラッグ＆ドロップ（FR-PRJ-02）がドラッグ元で使う |
| Editor.Core | `Inspector/Fields/AssetReferenceFieldViewModel.cs` | `SDEngine.Editor.Core.Inspector.Fields.AssetReferenceFieldViewModel` | アセット名か None を出す。`assetType` に合うアセットのドロップを受け、選択リストを開く。割り当ては Undo のコマンド（FR-EDT-08） |
| Editor.Core | `Inspector/Fields/AssetReferenceListFieldViewModel.cs` | `AssetReferenceListFieldViewModel`（FR-INS-02 の `FieldRowViewModel` の派生） | `ftype` が `list` で `element` が `ref`（`{"kind":"asset"}`）のフィールドの行（D-EDT-27）。Unity の配列の見せ方: 折りたたみの見出し（ラベルは Nicify の名前。「Materials」）、要素の数（`Count`。数を入れると末尾で増減する）、要素ごとの `AssetReferenceFieldViewModel`（ラベルは「Element 0」「Element 1」…。Unity と同じ）、「+」（末尾に None を足す）と「−」（末尾を消す。0 個のときは無効）。並べ替えは作らない（25_Inspector §5 の Animator の Clips と同じ）。要素数の変更と要素の割り当ては、それぞれ Undo 1 回（`SetFieldsCommand` で並び全体を置き換える）。要素の型情報は FR-INS-05 で足した `FieldSchema.Element` |
| Editor.Core | `Inspector/Fields/EntityReferenceFieldViewModel.cs` | `EntityReferenceFieldViewModel` | エンティティ名か None を出す。`requires` のコンポーネントを持つエンティティのドロップ（Hierarchy の行）を受け、選択リスト（シーンのエンティティの一覧）を開く。割り当ては Undo のコマンド（FR-EDT-08）。参照先が消えたら None と出す |
| Editor.Core | `Inspector/InspectorViewModelBuilder.cs`（FR-INS-03 で作ったものに足す） | — | `ftype` が `ref` のフィールドに、`kind` に合わせてアセット参照とエンティティ参照の欄を作る。`ftype` が `list` で要素がアセット参照のフィールドに `AssetReferenceListFieldViewModel` を作る（FR-INS-03 では、どちらも行を作っていなかった）。要素がアセット参照でない並びは、使う型が出るまで行を作らない |
| Editor.Core | `Inspector/AssetPickerViewModel.cs` | `AssetPickerViewModel` | 選択リスト。検索欄（Project の検索、FR-PRJ-07 の仕組み）、None、`assetType` に合うアセットの一覧（サブアセットは別の行）。ダブルクリックで割り当てて閉じる |
| Editor | `Inspector/Fields/AssetReferenceField.xaml`、`Inspector/Fields/AssetReferenceListField.xaml`、`Inspector/AssetPickerWindow.xaml` | WPF のビュー | 欄、並びの行、選択リスト。AutomationId を付ける（並びは `Inspector.MeshRenderer.materials`、要素の数は `.Size`、要素は `.Element0` のように足す。FR-INS-05 の AutomationId の形） |
| Editor.Tests | `Inspector/AssetReferenceFieldViewModelTests.cs`、`Inspector/AssetReferenceListFieldViewModelTests.cs`、`Inspector/EntityReferenceFieldViewModelTests.cs`、`Inspector/AssetPickerViewModelTests.cs` | xUnit | 下の動作検証 |
| テストシーン | `Tests/Scenes/inspector_basic.scene`（FR-INS-05 で作ったものを変える） | — | Cube の Mesh Renderer の `materials` に、内蔵の既定のマテリアル（FR-PLC-03 の `BuiltinAssets` の `DefaultMaterial`。GUID `5d3e0000000000000000000000000001`、fileID 10303）の参照を 1 つ足す（`- {fileID: 10303, guid: 5d3e0000000000000000000000000001, type: 2}`）。Mesh Filter の `mesh` は無参照のまま |
| UI テスト | `Tests/Editor.UiTests/Inspector/BasicComponentsTests.cs`（FR-INS-05 で作ったものに足す） | FlaUI | 受け入れ条件 3。`--test-scene Tests/Scenes/inspector_basic.scene --select Cube`（D-EDT-19）で起動し、Mesh Renderer の Materials の行が S-03 の並びと名前で出ることを足す（FR-INS-05 の `Inspector_shows_the_mesh_filter_and_mesh_renderer_headers` の続き） |
| Editor.Tests | `Inspector/FieldViewModelTests.cs`（FR-INS-03 で作ったものに足す） | xUnit | 受け入れ条件 2。`ftype` が `ref`（`{"kind":"asset"}`）のフィールドに `AssetReferenceFieldViewModel` が作られ、`assetType` を持つ（FR-INS-03 の `Each_ftype_creates_its_view_model` に足す） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト（ドラッグ＆ドロップ） | 合う種類のアセットの `AssetDragData` を落とすと GUID（とサブアセットの fileID）が入り、合わない種類は受け付けない。Undo で元に戻る | `Build/test-log.txt` の xUnit の結果 |
| 1. ViewModel テスト（並び。D-EDT-27） | `AssetReferenceListFieldViewModelTests`: Mesh Renderer の型情報（`materials`）から並びの行ができる。「+」で None の要素が末尾に増え、「−」で末尾が消え（0 個で無効）、要素の数を 3 にすると末尾に None が足される。要素に Material の `AssetDragData` を落とすと GUID が入り、Material でない種類は受け付けない。それぞれ Undo 1 回で戻る | `Build/test-log.txt` の xUnit の結果 |
| 1. ViewModel テスト（選択リスト） | 選択リストに合う種類のアセットだけが並び（サブアセットは別の行）、検索で絞られ、ダブルクリックで割り当たって閉じ、None で外れる。Undo で元に戻る | 同上 |
| （補助）Profile の欄 | Volume の Profile の欄に既存の Profile を割り当てられ、GUID で保存される | 同上 |
| （FR-INS-03 から）エンティティ参照の欄 | 型情報の見本の `{"kind":"entity","requires":["Transform"]}` のフィールドに欄ができ、`requires` に合うエンティティのドロップで GUID が入り、合わないものは受け付けない。Undo で元に戻る | 同上 |
| 2. アセット参照の型の ViewModel（FR-INS-03 から） | `FieldViewModelTests` に足したアセット参照の型のテスト | `Build/test-log.txt` の xUnit の結果 |
| 3. Mesh Renderer の Materials の行（FR-INS-05 から） | `BasicComponentsTests`（FlaUI。L2。`--select Cube`）で、Cube の Mesh Renderer に Materials の行（ラベル「Materials」、要素の数、この要件で `inspector_basic.scene` の Cube の `materials` に足す Material の参照 1 つの「Element 0」。参照は内蔵プリミティブ（FR-PLC-03）の既定のマテリアル `{fileID: 10303, guid: 5d3e0000000000000000000000000001, type: 2}`。決めたこと（D-PH-37）の 1）が S-03 の並びと名前で出る。デスクトップが無ければ理由付きの SKIP | `Build/test-results.txt` の UI 自動化の行 |

### 先に要るもの

- GUID と .meta（FR-PRJ-05）
- 内蔵プリミティブ（FR-PLC-03。`inspector_basic.scene` の Cube の `materials` に入れる既定のマテリアルの固定 GUID と fileID）
- 並びのフィールドの最小の形（基本コンポーネントの Inspector 表示、FR-INS-05。`FieldSchema.Element` と Mesh Renderer の `materials`）
- 型情報からの自動表示（FR-INS-03）、基本コンポーネントの Inspector 表示（FR-INS-05。Materials の行の UI テスト）、Volume の Inspector（FR-INS-06）、全編集操作の Undo / Redo（FR-EDT-08）
- Hierarchy のツリー表示と複数選択（FR-HIE-01。エンティティ参照の欄へのドロップ元）
- Project の検索（FR-PRJ-07。選択リストの絞り込みに同じ仕組みを使う）
- Project の一覧からドラッグを始める部分と、実際のマウスのドラッグの UI 自動化は、このあとの FR-PRJ-02 で作る

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 選択リストの形: Unity の Object Picker と同じく、検索欄、None、合う種類のアセットの一覧を出し、ダブルクリックで割り当てて閉じる。
2. サブアセットの見せ方: Unity と同じく、サブアセットを親のアセットと別の行で並べる。
3. アセット参照の型: 型情報からの自動表示（FR-INS-03）のアセット参照の型（欄）は、この要件で作り、その受け入れ条件もここで確かめる（D-PH-20）。
4. エンティティ参照の欄は、アセット参照の欄と一緒にこの要件で作る（FR-INS-03 の決めたことの 1）。Mesh Renderer の Materials の行の UI 自動化も、この要件の受け入れ条件で確かめる（D-PH-20）。
5. Materials の行（2026-11-23。D-EDT-27。仮の ID）: Materials は Material の参照の並び（実装済みの `SchemaWriter.cpp` の `list`）なので、1 つの参照の欄ではなく、並びの行（Unity の配列の見せ方: 要素の数、要素ごとの欄「Element N」、「+」と「−」。並べ替えは作らない。17 の Animator の Clips と同じ）をこの要件で作る。仕様書（25_Inspector の FR-INS-03、FR-INS-07 の行、S-03 の注、3.7 節）を先に直した。並びのデータは、C++ の型と型情報の `element` を FR-EDT-03 で、YAML の並びと `FieldSchema.Element` を FR-INS-05 で作ってある（FR-INS-05 の決めたこと（D-PH-37）の 1）。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

1. `inspector_basic.scene` の Cube の `materials` に足す Material の参照: このまとまりには Material のアセットのファイル（`.mat`）が無いので、表で前にある内蔵プリミティブ（FR-PLC-03）の既定のマテリアル（`BuiltinAssets` の `DefaultMaterial`。固定 GUID `5d3e0000000000000000000000000001`、fileID 10303。C# は生成物 `BuiltinAssets.DefaultMaterial`）を使う。YAML は `- {fileID: 10303, guid: 5d3e0000000000000000000000000001, type: 2}`。Unity でも Cube の既定の Material は内蔵の `Default-Material` を指すので、それと同じ形になる。テスト用の `.mat` と `.meta` は作らない。impl/03 の実装（コミット 842203e）に合わせた。

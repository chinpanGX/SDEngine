# FR-INS-06 Volume の Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、3.4 節、S-02）、[13_Volume](../../仕様書/描画/13_Volume.md)、決定記録（D-EDT-19。UI テストの選択）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 編集 → 保存 → 読み込みの往復で差分がない。
2. ViewModel テスト: Add Override の検索文字による絞り込み、カテゴリごとの分類、追加済みのオーバーライドの無効フラグ。
3. UI 自動化（FlaUI）: S-02 の要素（Mode、Weight、Priority、Profile、ALL / NONE、行ごとの override チェック）が存在し、チェックが外れた行は IsEnabled が false（画素は判定しない）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Inspector/Volume/VolumeEditorViewModel.cs` | `SDEngine.Editor.Core.Inspector.Volume.VolumeEditorViewModel` | Volume のコンポーネントの CustomEditor（C# の属性で自己登録。D-EDT-09）。Mode、Weight、Priority、Profile（New / Clone とパスの表示）とオーバーライドの一覧 |
| Editor.Core | `Inspector/Volume/ProfileFileNamer.cs` | `ProfileFileNamer` | New / Clone で作るファイルのパス。New は、シーンのファイルの隣のシーン名のフォルダ（`Assets/Scenes/<シーン名>/`。D-ENG-52）に「<エンティティ名> Profile.volumeprofile」。シーンがまだ保存されていないときは `Assets/` の直下。Clone は元の Profile と同じフォルダに「<元の名前> 1.volumeprofile」。参照はパスで持つ（D-VOL-11） |
| Editor.Core | `Inspector/Volume/VolumeComponentViewModel.cs` | `VolumeComponentViewModel` | オーバーライドの折りたたみヘッダ（active のチェック、(?)、⋮ の Reset / Remove。D-VOL-09）と ALL / NONE。(?) はヘルプの URL の表（D-EDT-17）に無い型では無効にする |
| Editor.Core | `Inspector/Volume/VolumeParameterViewModel.cs` | `VolumeParameterViewModel` | 「override チェック ｜ ラベル ｜ 値」の行。チェックが外れた行は編集できない。override と値の読み書きは、実装済みの FR-EDT-02 の `FieldViewModel`（`HasOverride`、`IsOverridden`、`SetOverride`、`SetValue`）を使う。オーバーライド 1 つ分の行は `InspectorViewModelBuilder.Build(ComponentSchema, ComponentData)` に `SchemaDocument.FindVolumeOverride` の型情報を渡して作る（`Build(SchemaDocument, ...)` は `components` しか引かない）。値の部品は FR-INS-03 の型ごとの部品を使う。Texture はパスか None、Curve はキーの数を読み取り専用で出す（値は ViewModel の API で変えられる）。Texture の値の GUID 参照の形は D-EDT-32 (2)（`{fileID, guid, type: 3}`、Texture 本体の fileID は 0） |
| Editor.Core | `Inspector/Volume/AddOverrideViewModel.cs` | `AddOverrideViewModel` | 型情報の `volumeOverrides`（`SchemaDocument.VolumeOverrides`。FR-VOL-01 で足す。D-VOL-14）だけから、検索、カテゴリ（D-VOL-10）、追加済みの無効フラグを作る。`components` は見ない |
| Editor.Core | `Commands/` の Volume のコマンド | パラメータの変更、override の切替、追加、削除、Reset | すべて Undo できる（FR-EDT-08）。スライダーのドラッグは 1 回にまとめる。Profile の編集はメモリ上の Profile に入れ、未保存マークを付ける（3.4 節） |
| Editor | `Inspector/Volume/VolumeEditorView.xaml`、`AddOverridePopup.xaml` | WPF のビュー | S-02 の並び。UI 自動化のための AutomationId を付ける |
| Editor.Tests | `Inspector/VolumeEditorViewModelTests.cs`、`Inspector/AddOverrideViewModelTests.cs` | xUnit | 受け入れ条件 1、2。オーバーライドの型は、型情報の見本（FR-INS-02 の `SchemaFixtures` と同じ形の JSON の `volumeOverrides` の節）で与える。見本の `components` に置いた型が Add Override に出ないことも確かめる |
| RenderPipeline | `Volume/Overrides/DummyOverrideA.h/.cpp`（最小の形。D-PH-17） | `DummyOverrideA`（`VolumeComponent` の派生） | 受け入れ条件 3 の行ごとの override チェックを確かめるための、C++ に登録されたオーバーライド。自己登録のマクロで登録し（D-EDT-09）、Float と Bool のパラメータを 1 つずつ持つ。すぐ後ろのテスト用ダミーオーバーライド（FR-VOL-03）が、`DummyOverrideB` を足して Vector4 を除く 9 型に広げる（Vector4 は FR-PP-04 で足して 10 型にする。D-VOL-15、D-VOL-16） |
| Editor.UiTests | `VolumeInspectorUiTests.cs` | xUnit ＋ FlaUI | 受け入れ条件 3。Global Volume を持つテストシーン（`Tests/Scenes/<名前>.scene`。D-ENG-59）を `--test-scene` で読み、`--select <Global Volume のエンティティ名>`（D-EDT-19。FR-INS-05 で作る）で選んだ状態で起動する |

- 既にある Profile を欄に割り当てること（ドラッグ＆ドロップと選択リスト）はアセット参照フィールドの割り当て（FR-INS-07）、Texture の欄の画面からの編集は FR-INS-07、Curve の画面からの編集は Color Curves 用カーブエディタ（FR-INS-10）で足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 往復で差分がない | ViewModel を通して Mode、Weight、Priority とオーバーライドを編集し、保存（Volume Profile の保存と読み込み、FR-VOL-02）して読み込み直し、完全一致 | `Build/test-log.txt` の xUnit の結果 |
| 2. Add Override の絞り込み、分類、無効フラグ | `AddOverrideViewModelTests`: 型情報の見本のオーバーライドで、検索文字で候補が絞られる、カテゴリごとに分かれる、追加済みの型の無効フラグが立つ | 同上 |
| 3. S-02 の要素と IsEnabled | UI 自動化で Global Volume を `--select` で選んで起動し（D-EDT-19）、Mode、Weight、Priority、Profile、ALL / NONE、行ごとの override チェックの要素を確かめ、チェックを外した行の値の要素が IsEnabled = false | `Build/test-log.txt` の UI 自動化の結果 |
| （補助）一覧の出どころ（D-VOL-14） | `AddOverrideViewModelTests`: `components` にある型は候補に出ず、`volumeOverrides` の型だけが出る | xUnit の結果 |
| （補助）New / Clone のパスと (?) | `ProfileFileNamer` のパス（シーンが保存済み、未保存、Clone）と、表に無い型の (?) が無効 | xUnit の結果 |

### 先に要るもの

- Volume のコア（FR-VOL-01。`schema.json` の `volumeOverrides` と `SchemaDocument.VolumeOverrides`）、Volume Profile の保存と読み込み（FR-VOL-02）
- Inspector のヘッダ（FR-INS-01）、コンポーネントの折りたたみヘッダと行（FR-INS-02）、型情報からの自動表示（FR-INS-03）
- 全編集操作の Undo / Redo（FR-EDT-08）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）
- `Tests/Editor.UiTests/`（D-TST-09。UI 自動化を最初に使う要件で作る）
- 受け入れ条件 3 の行ごとの override チェックには、C++ に登録されたオーバーライドが 1 つ以上要る。すぐ後ろのテスト用ダミーオーバーライド（FR-VOL-03）が持つ部品だが、この要件で最小の `DummyOverrideA` を作り、自分の番で確かめ終える（D-PH-17）。FR-VOL-03 はそれを広げる

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. New / Clone のファイル: Unity と同じく、シーンのファイルの隣にシーン名のフォルダを作り、New は「<エンティティ名> Profile.volumeprofile」、Clone は元の Profile と同じフォルダに「<元の名前> 1.volumeprofile」。参照はパスで持つ（D-VOL-11）。シーンは `Assets/Scenes/`（D-ENG-52）。
2. 既存の Profile の割り当て: ここでは New / Clone とパスの表示だけにし、割り当ては FR-INS-07 で足す。
3. Texture と Curve の行: Texture はパスか None、Curve はキーの数を読み取り専用で出す。値の編集は ViewModel の API でテストから行い、画面からの編集は FR-INS-07 と FR-INS-10 で足す。
4. マニュアルのページが無い型の (?): 無効にする。
- 並びの問題（D-PH-16、D-PH-17）: FR-INS-06 と「テスト用ダミーオーバーライド」（FR-VOL-03）は互いに依存するので、表で隣り合わせて続けて作る。ダミーのオーバーライドの C++ の登録は、この要件で最小の形（`DummyOverrideA`。Float と Bool）を作り、この要件の受け入れ条件はこの要件の番で確かめる（D-PH-17）。FR-VOL-03 で 9 型（Vector4 を除く。Vector4 は FR-PP-04 で足して 10 型にする。D-VOL-15、D-VOL-16）に広げたあと、この要件のテストも回し直し、2 つを一緒に確かめる（D-PH-16）。
5. Add Override の一覧の出どころ（D-VOL-14。仮の ID）: `SchemaDocument.VolumeOverrides`（`schema.json` の `volumeOverrides`）だけを読む。`DummyOverrideA` は `SDENGINE_VOLUME_COMPONENT`（FR-VOL-01）で登録し、`SDENGINE_COMPONENT` では登録しない（Add Component に出さない）。

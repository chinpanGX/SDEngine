# FR-INS-06 Volume の Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [04 Volume のコアと Inspector](../04_VolumeのコアとInspector.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、3.4 節、S-02）、[13_Volume](../../仕様書/描画/13_Volume.md)、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 編集 → 保存 → 読み込みの往復で差分がない。
2. ViewModel テスト: Add Override の検索文字による絞り込み、カテゴリごとの分類、追加済みのオーバーライドの無効フラグ。
3. UI 自動化（FlaUI）: S-02 の要素（Mode、Weight、Priority、Profile、ALL / NONE、行ごとの override チェック）が存在し、チェックが外れた行は IsEnabled が false（画素は判定しない）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Inspector/Volume/VolumeEditorViewModel.cs` | `SDEngine.Editor.Core.Inspector.Volume.VolumeEditorViewModel` | Volume のコンポーネントの CustomEditor（C# の属性で自己登録。D-EDT-09）。Mode、Weight、Priority、Profile（New / Clone）とオーバーライドの一覧 |
| Editor.Core | `Inspector/Volume/VolumeComponentViewModel.cs` | `VolumeComponentViewModel` | オーバーライドの折りたたみヘッダ（active のチェック、(?)、⋮ の Reset / Remove。D-VOL-09）と ALL / NONE |
| Editor.Core | `Inspector/Volume/VolumeParameterViewModel.cs` | `VolumeParameterViewModel` | 「override チェック ｜ ラベル ｜ 値」の行。チェックが外れた行は編集できない |
| Editor.Core | `Inspector/Volume/AddOverrideViewModel.cs` | `AddOverrideViewModel` | 型情報のオーバーライドの一覧から、検索、カテゴリ（D-VOL-10）、追加済みの無効フラグを作る |
| Editor.Core | `Commands/` の Volume のコマンド | パラメータの変更、override の切替、追加、削除、Reset | すべて Undo できる（FR-EDT-08）。スライダーのドラッグは 1 回にまとめる。Profile の編集はメモリ上の Profile に入れ、未保存マークを付ける（3.4 節） |
| Editor | `Inspector/Volume/VolumeEditorView.xaml`、`AddOverridePopup.xaml` | WPF のビュー | S-02 の並び。UI 自動化のための AutomationId を付ける |
| Editor.Tests | `Inspector/VolumeEditorViewModelTests.cs`、`Inspector/AddOverrideViewModelTests.cs` | xUnit | 受け入れ条件 1、2 |
| Editor.UiTests | `VolumeInspectorUiTests.cs` | xUnit ＋ FlaUI | 受け入れ条件 3 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 往復で差分がない | ViewModel を通して Mode、Weight、Priority とオーバーライドを編集し、保存（Volume Profile の保存と読み込み、FR-VOL-02）して読み込み直し、完全一致 | `Build/test-log.txt` の xUnit の結果 |
| 2. Add Override の絞り込み、分類、無効フラグ | `AddOverrideViewModelTests`: 検索文字で候補が絞られる、カテゴリごとに分かれる、追加済みの型の無効フラグが立つ。選べるのはダミー 2 種だけの時点（S-02 の注）で確かめる | 同上 |
| 3. S-02 の要素と IsEnabled | UI 自動化で Global Volume を選び、Mode、Weight、Priority、Profile、ALL / NONE、行ごとの override チェックの要素を確かめ、チェックを外した行の値の要素が IsEnabled = false | `Build/test-log.txt` の UI 自動化の結果 |

### 先に要るもの

- Volume のコア（FR-VOL-01）、Volume Profile の保存と読み込み（FR-VOL-02）、テスト用ダミーオーバーライド（FR-VOL-03）
- Inspector のヘッダ（FR-INS-01）、コンポーネントの折りたたみヘッダと行（FR-INS-02）、型情報からの自動表示（FR-INS-03）
- 全編集操作の Undo / Redo（FR-EDT-08）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）
- ランタイム画像の Scene View 表示（FR-SV-01。`Tests/Editor.UiTests/` を作る所）

### 確認したいこと（決まるまで作業の計画に書かない）

1. Profile の New / Clone で作るファイルの場所と名前。アセットの新規作成（FR-PRJ-04）と GUID と .meta（FR-PRJ-05）は次のまとまり。おすすめ: Unity と同じく、シーンのファイルの隣にシーン名のフォルダを作り、New は「<エンティティ名> Profile.volumeprofile」、Clone は元の Profile と同じフォルダに「<元の名前> 1.volumeprofile」で作る。参照はパスで持つ（D-VOL-11）。
2. 既にある Profile を Profile の欄に入れる方法。ドラッグ＆ドロップと選択リスト（アセット参照フィールドの割り当て、FR-INS-07）は次のまとまり。おすすめ: このまとまりでは New / Clone とパスの表示だけにし、既存の Profile の割り当ては FR-INS-07 で足す。
3. Texture と Curve のパラメータの行の表示。アセット参照の欄（FR-INS-07）と Color Curves 用カーブエディタ（FR-INS-10）は後のまとまり。おすすめ: Texture はパスか None を読み取り専用で出し、Curve はキーの数を読み取り専用で出す。値の編集は ViewModel の API でテストから行い、画面からの編集は FR-INS-07 と FR-INS-10 で足す。
4. ダミーのオーバーライドの (?)（Unity のマニュアルに同名のページが無い）。おすすめ: ページが無い型は (?) を無効にする。

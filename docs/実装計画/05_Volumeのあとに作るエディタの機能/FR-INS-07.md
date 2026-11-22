# FR-INS-07 アセット参照フィールドの割り当て

| 項目 | 内容 |
|---|---|
| まとまり | [05 Volume のあとに作るエディタの機能](../05_Volumeのあとに作るエディタの機能.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、3.4 節）、[26_Project](../../仕様書/エディタ/26_Project.md)、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

要件は「アセット参照のフィールドは、ドラッグ＆ドロップと選択リストのどちらでも割り当てられる」。

### 作るファイルとクラス（名前と役割だけ）

型情報の参照は `{"kind":"asset","assetType":…}`（3.4 節）。エディタの土台の表の補足のとおり、型情報からの自動表示（FR-INS-03）のアセット参照の型は、ここで足す。Volume の Profile の欄もパスから GUID の参照に替わる（D-VOL-11）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Inspector/Fields/AssetReferenceFieldViewModel.cs` | `SDEngine.Editor.Core.Inspector.Fields.AssetReferenceFieldViewModel` | アセット名か None を出す。`assetType` に合うアセットのドロップを受け、選択リストを開く。割り当ては Undo のコマンド（FR-EDT-08） |
| Editor.Core | `Inspector/AssetPickerViewModel.cs` | `AssetPickerViewModel` | 選択リスト。`assetType` に合うアセット（サブアセットを含む）の一覧と None |
| Editor | `Inspector/Fields/AssetReferenceField.xaml`、`Inspector/AssetPickerWindow.xaml` | WPF のビュー | 欄と選択リスト。AutomationId を付ける |
| Editor.Tests | `Inspector/AssetReferenceFieldViewModelTests.cs`、`Inspector/AssetPickerViewModelTests.cs` | xUnit | 下の動作検証 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト（ドラッグ＆ドロップ） | 合う種類のアセットの `AssetDragData` を落とすと GUID（とサブアセットの fileID）が入り、合わない種類は受け付けない。Undo で元に戻る | `Build/test-log.txt` の xUnit の結果 |
| 1. ViewModel テスト（選択リスト） | 選択リストに合う種類のアセットだけが並び、選ぶと割り当たり、None で外れる。Undo で元に戻る | 同上 |
| （補助）Profile の欄 | Volume の Profile の欄に既存の Profile を割り当てられ、GUID で保存される | 同上 |

### 先に要るもの

- GUID と .meta（FR-PRJ-05）、Project のドラッグ＆ドロップ（FR-PRJ-02。`AssetDragData`）
- 型情報からの自動表示（FR-INS-03）、Volume の Inspector（FR-INS-06）、全編集操作の Undo / Redo（FR-EDT-08）
- Project の検索（FR-PRJ-07。選択リストの絞り込みに同じ仕組みを使える）

### 確認したいこと（決まるまで作業の計画に書かない）

1. 選択リストの形。おすすめ: Unity の Object Picker と同じく、検索欄、None、合う種類のアセットの一覧を出し、ダブルクリックで割り当てて閉じる。
2. サブアセット（glTF の中のメッシュなど）の選択リストでの見せ方。おすすめ: Unity と同じく、サブアセットを親のアセットと別の行で並べる。

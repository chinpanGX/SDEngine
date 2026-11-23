# FR-INS-10 Color Curves 用カーブエディタ

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、D-PP-05（カーブエディタは自作）、D-EDT-09、D-EDT-10）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Curve の保存形式、Profile をファイルに書く時期）、D-ENG-52 の (6)、D-ENG-62 (8)、D-TST-04（シリアライズの往復）、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は 03 の作業の計画（`VolumeProfileDocument`、`VolumeProfileSerializer`、`DirtyAssetTracker`、`VolumeEditorViewModel`、`VolumeComponentViewModel`、`VolumeParameterViewModel`、`UndoStack.BeginTransaction`、`CustomEditorAttribute`、`PropertyDrawerAttribute`、`EditorRegistry`）と、このまとまりの FR-PP-04（`ColorCurves`、`AnimationCurve` の `inTangent` / `outTangent` / `preWrapMode` / `postWrapMode`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. カーブの編集と保存の往復。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Assets/AnimationCurveData.cs` | `SDEngine.Editor.Core.Assets.AnimationCurveData`、`CurveKey`、`CurveWrapMode` | Curve パラメータの値。キーの並び（`Time`、`Value`、`InTangent`、`OutTangent`）と `PreWrapMode`、`PostWrapMode`（Unity の AnimationCurve と同じ名前。ファイルでは `m_Curve` の `inSlope`、`outSlope` と `m_PreInfinity`、`m_PostInfinity`。D-ENG-62 (8)。weighted は持たない）。変えられない値の型（record）にし、編集は新しい値を作る。`Evaluate(time)` は C++ の `AnimationCurve::Evaluate`（FR-PP-04）と同じ式 |
| Editor.Core | `Assets/VolumeProfileDocument.cs`、`Assets/VolumeProfileSerializer.cs`（変える） | — | Curve のパラメータの値を `AnimationCurveData` で持つ（FR-VOL-02 で汎用の入れ物にしていた形を、型付きにする）。YAML の読み書きは FR-VOL-02 の形のまま |
| Editor.Core | `Inspector/Volume/CurveEditorViewModel.cs` | `SDEngine.Editor.Core.Inspector.Volume.CurveEditorViewModel` | 1 本のカーブの編集。座標はカーブの空間（time と value）で受け、画素との変換は `CurveViewTransform` に分ける。キーの追加（ダブルクリック）、移動（ドラッグ）、削除（Delete キー）、接線の向きのドラッグだけを作る（接線のモードの切り替えとプリセットは作らない）。ドラッグは `UndoStack.BeginTransaction`（FR-EDT-08）で 1 回の Undo にまとめ、追加と削除は 1 回の Undo。変更は FR-INS-06 の Volume のパラメータの変更のコマンド（カーブの値をまるごと置き換える）で、メモリ上の Profile に入れ、未保存マークを付ける（保存は Ctrl+S。13_Volume §3.2） |
| Editor.Core | `Inspector/Volume/CurveViewTransform.cs` | `CurveViewTransform` | 描く領域の大きさと、表示する time と value の範囲から、画素とカーブの空間を変換する。キーと接線の当たり判定の半径（画素） |
| Editor.Core | `Inspector/Volume/ColorCurvesEditorViewModel.cs` | `ColorCurvesEditorViewModel` | Color Curves の 8 本（Master / Red / Green / Blue / Hue vs Hue / Hue vs Sat / Sat vs Sat / Lum vs Sat）から編集するカーブを選び、選んだカーブの `CurveEditorViewModel` を出す。カーブごとの override のチェックは FR-INS-06 の `VolumeParameterViewModel` のまま。Color Curves のオーバーライドの表示への登録は決めたこと 3 |
| Editor.Core | `Inspector/Volume/CurveParameterViewModel.cs` | `CurveParameterViewModel` | Color Curves 以外の Curve 型のパラメータの行（FR-INS-06 ではキーの数を読み取り専用で出していた）。`[PropertyDrawer("Curve")]`（FR-EDT-11）で登録し、行を開くと `CurveEditorViewModel` を出す |
| Editor | `Inspector/Volume/CurveEditorControl.xaml(.cs)` | `CurveEditorControl` | カーブを描き、キーと接線をマウスで動かす WPF の部品。マウスとキーの入力をカーブの空間に変えて ViewModel に渡すだけにし、判断は ViewModel に置く。AutomationId は `Inspector.CurveEditor` |
| Editor | `Inspector/Volume/ColorCurvesEditorView.xaml` | — | 8 本の切り替えのボタンとカーブエディタ（Unity の Color Curves の Inspector と同じ並び） |
| Tests | `Tests/Editor.Tests/Inspector/CurveEditorViewModelTests.cs` | — | 受け入れ条件 1。Undo で編集前に戻ること。Hue vs Hue の端がつながること |
| Tests | `Tests/Editor.Tests/Assets/AnimationCurveDataTests.cs` | — | C# の `Evaluate` が、C++ と同じ見本（`Tests/Data/Volume/curve_samples.json`。D-TST-09）の値と一致すること |

- エディタの中は機能ごとのフォルダ（D-ENG-52 の (6)）なので、Inspector の部品は `Inspector/Volume/`、値の型は Profile と同じ `Assets/` に置く。
- 繰り返すカーブ（Hue vs Hue、Hue vs Sat）は、URP と同じく色相の軸で端がつながるカーブとして扱い、`PreWrapMode` と `PostWrapMode` を Loop にする（決めたこと）。描くときは端をまたいで描き、端の近くのキーを動かしても、ほかのキーと順が入れ替わらないようにする。

### 手順

1. `AnimationCurveData` を作り、`VolumeProfileDocument` と `VolumeProfileSerializer` の Curve の値をこの型にする。FR-VOL-02 の往復のテスト（`VolumeProfileSerializerTests`）がそのまま通ることを確かめる。
2. `AnimationCurveDataTests` を書く。C++ の `AnimationCurveTests`（FR-PP-04）と同じ見本の値を `Tests/Data/Volume/curve_samples.json` に置き、両方のテストが読む。
3. `CurveViewTransform` と `CurveEditorViewModel` を作る。テストを先に書く（下の 1、2）。
4. `ColorCurvesEditorViewModel` と `CurveParameterViewModel` を作り、登録する（決めたこと 3）。
5. `CurveEditorControl` と `ColorCurvesEditorView` を作る。
6. エディタを起動して、Color Curves のカーブを編集し、ランタイムの絵が変わることを手で確かめ、スクリーンショットを残す。

### テストコード

```csharp
// Tests/Editor.Tests/Inspector/CurveEditorViewModelTests.cs
[Fact]
public void Edited_curve_round_trips_through_the_profile_file()  // 受け入れ条件 1
{
    var fixture = new VolumeProfileFixture(withColorCurves: true);   // メモリ上の Profile と UndoStack
    var editor = fixture.OpenCurveEditor("ColorCurves", "master");
    editor.AddKeyAt(time: 0.25, value: 0.4);                         // ダブルクリック
    editor.DragKey(index: 1, toTime: 0.3, toValue: 0.5);             // ドラッグ（1 回の Undo）
    editor.DragOutTangent(index: 1, slope: 1.5);
    editor.DeleteKey(index: 2);
    var edited = editor.Curve;

    var path = fixture.SaveToTempFile();                             // VolumeProfileSerializer
    var reloaded = VolumeProfileSerializer.Load(path);
    Assert.Equal(edited, reloaded.GetCurve("ColorCurves", "master"));   // 完全一致（D-TST-04）
    Assert.Equal(File.ReadAllBytes(path), fixture.SaveToBytes(reloaded));
}

[Fact]
public void Dragging_a_key_is_undone_in_one_step()
{
    // DragKey の途中で 3 回動かし、Undo 1 回で編集前のカーブに戻る。UndoCount が 1 だけ増える
}

[Fact]
public void Hue_vs_hue_wraps_at_the_ends_of_the_hue_axis()
{
    // Hue vs Hue に time 0.95 のキーを足すと、Evaluate(0.02) が time -0.05 のキーとして補間した値になる（Loop）
}
```

- `VolumeProfileFixture` は FR-INS-06 の `VolumeEditorViewModelTests` の組み立て（型情報の見本で Profile を作る）を使い回す。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. カーブの編集と保存の往復 | `CurveEditorViewModelTests`: キーを足し、動かし、消し、接線を変えたあと、Profile を保存して読み込み直し、カーブが完全一致する。書いたファイルのバイト列も、読み込み直して書いたものと一致する（D-TST-04 のシリアライズの往復） | `Build/test-log.txt` の xUnit の結果 |
| （関連）Undo と繰り返すカーブ | 同じテストのファイルの 2 つのテスト | 同上 |
| （関連）C# と C++ のカーブの評価が同じ | `AnimationCurveDataTests` と C++ の `AnimationCurveTests` が同じ見本を読んで通る | 同上 |
| （関連）描画への反映 | 編集したカーブで、カラーグレーディング効果（FR-PP-04）の LUT が変わることを、ランタイムを起動して手で確かめ、スクリーンショットを残す（合否には入れない） | スクリーンショット |
| （規約）C# の警告 0、全体 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- カラーグレーディング効果（FR-PP-04。Color Curves と `AnimationCurve`）
- Volume の Inspector（FR-INS-06）、Volume Profile の保存と読み込み（FR-VOL-02）
- 全編集操作の Undo / Redo（FR-EDT-08）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）
- C# の単体テスト（FR-TST-03）

### 実装で確かめること

- FR-INS-06 の `VolumeParameterViewModel` が、パラメータの型ごとの行を `PropertyDrawerAttribute` の一覧から選んでいるか。選んでいなければ、`VolumeParameterViewModel` の中で Curve のときだけ `CurveParameterViewModel` を使う形にする。
- C# と C++ のカーブの評価の差（`double` と `float`）。見本の比べ方の許容値は、C++ の `float` に合わせて `Tests/tolerances.json` に置く。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 作る操作は、キーの追加（ダブルクリック）、移動（ドラッグ）、削除（Delete キー）、接線の向きのドラッグだけ。接線のモードの切り替え（Unity の Auto / Linear / Constant など）と、カーブのプリセットは作らない。
2. Hue vs Hue などの繰り返すカーブは、URP と同じく色相の軸で端がつながるカーブとして扱い、`preWrap` と `postWrap` を Loop にする。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: `CustomEditorAttribute`（FR-EDT-11）に、コンポーネントの型の名前と同じ形で Volume のオーバーライドの型の名前（`"ColorCurves"`）も渡せるようにする。`VolumeComponentViewModel` は、オーバーライドを出すときに `EditorRegistry` の一覧から同じ名前の専用の画面を探し、あれば `ColorCurvesEditorViewModel` を、無ければ汎用の行を出す。理由: Unity の `VolumeComponentEditor` と同じ形で、ほかのオーバーライドに専用の画面を足すときも属性を 1 つ付けるだけで済む。
4. 自己解決（D-PH-31）: カーブエディタの表示は、Unity の Color Curves と同じく time も value も 0〜1 の正方形に固定し、ズームとパンは作らない（範囲の外にキーを動かせない）。範囲は `CurveEditorViewModel` の `TimeRange` と `ValueRange` の 2 つの値に置き、描画と当たり判定はこの値から求める。理由: Color Curves の 8 本はどれも 0〜1 の範囲で足り、ズームとパンが要るようになっても 2 つの値を変えられるようにするだけで済む。

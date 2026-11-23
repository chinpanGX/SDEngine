# FR-VOL-02 Volume Profile の保存と読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2、§3.2）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) 3.4 節、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)、決定記録（D-ENG-59。Profile は Unity と同じ YAML。D-ENG-61、D-ENG-62。YAML の細部）、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 編集 → 保存 → 読み込みの往復で差分がない（完全一致。D-TST-04）。

### 作るファイルとクラス（名前と役割だけ）

Profile のファイルを書くのはエディタだけ（D-EDT-03、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)）。ランタイムは読むだけ。Texture のパラメータの値は、アセット参照フィールドの割り当て（FR-INS-07）まではファイルのパスで持ち、FR-INS-07 で GUID に替える（D-EDT-33。Profile の欄は FR-PRJ-05 で替える。D-VOL-11）。GUID にしたあとの値は C++ の `AssetRef`（GUID と fileID）で持ち、YAML は `{fileID, guid, type: 3}`（Texture 本体の fileID は 0）で書く。前の形のパスは、ランタイムが `AssetRegistry` で GUID に引き直し、引けなければ無参照とする（D-EDT-32 (2)）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Assets/VolumeProfileDocument.cs` | `SDEngine.Editor.Core.Assets.VolumeProfileDocument` | メモリ上の Profile。コンポーネントは型の名前とパラメータ（override と値）の汎用の入れ物で持ち、型情報で検証する（D-ECS-08 と同じ考え方）。型情報に無いコンポーネントとパラメータは保持し、保存のときに書き戻す。編集で未保存マーク（*）を付け、編集は Undo のコマンドで行う（FR-EDT-08） |
| Editor.Core | `Assets/VolumeProfileSerializer.cs` | `VolumeProfileSerializer` | `.volumeprofile` の YAML の読み書き（VYaml。D-ENG-15、D-ENG-59）。外枠は `%YAML 1.1`、`%TAG !u! tag:unity3d.com,2011:`、1 オブジェクト 1 ドキュメントの `--- !u!<クラス ID> &<fileID>`（(A)）。Profile のドキュメント（114、`&11400000`、型名は `m_TypeName`、`components`（`m_` を付けない）にオーバーライドの `{fileID: <ID>}` の並び）と、オーバーライド 1 つにつき 1 ドキュメント（114、fileID は型名の UTF-8 の hash64、型名は `m_TypeName`）にする（(D)、D-ENG-61 (2)、(5)）。114 の最上位の鍵は `MonoBehaviour:`（D-ENG-61 (3)）。項目の名前は型情報の名前の `m_` 付き（(C)）。パラメータは `m_OverrideState` と `m_Value` の組（D-ENG-61 (2)）。値は bool が 0 / 1、enum が整数、Color が `{r: , g: , b: , a: }`、Vector2 が `{x: , y: }`（D-ENG-61 (1)）、GUID にしたあとの Texture が `{fileID, guid, type: 3}`（Texture 本体の fileID は 0。D-EDT-32 (2)）。Vector4 は FR-PP-04 で足し、`{x: , y: , z: , w: }` で書く（D-VOL-15）。fileID は符号付きの 64 bit 整数（D-ENG-61 (5)）。版はドキュメントごとの `serializedVersion`（(E)）。例は [13_Volume](../../仕様書/描画/13_Volume.md) §3.1。Curve は Unity の AnimationCurve の形（`m_Curve` の下にキーごとの `time`、`value`、`inSlope`、`outSlope`、と `m_PreInfinity`、`m_PostInfinity`。weighted は持たない。D-ENG-62 (8)）。enum の値は宣言の順に 0 から振る（D-ENG-62 (1)）。float は読み戻すと同じ値になる最短の 10 進表記（D-ENG-62 (5)） |
| Editor.Core | `Assets/DirtyAssetTracker.cs` | `DirtyAssetTracker` | 未保存のアセットの一覧。保存のコマンド（`SaveAllCommand`）で、未保存の Profile をすべて書く（シーンは書かない）。コマンドは File メニュー（FR-EDT-05 で使えない状態で置いた Save）につなぎ、Save はここから使える。シーンの保存と読み込み（FR-EDT-09）が、シーンと一緒に書く `SaveService` に替え、終了時の確認にもこの一覧を使う。Ctrl+S のキーは Unity 互換のショートカット（FR-EDT-07）でつなぐ（決めたこと（D-PH-37）の 1） |
| RenderPipeline | `Volume/VolumeProfileLoader.h/.cpp` | `LoadVolumeProfile()` | YAML（rapidyaml。D-ENG-14、D-ENG-59）から `VolumeProfile` を作る。失敗は `Result` で返す（rapidyaml の例外はこの関数の中で捕まえる）。ここではファイルから読む。接続中は `SyncDoc` の中の同じ YAML の文字列から作る（D-ENG-59 (E)。FR-EDT-14 でつなぐ） |
| Editor.Tests | `Assets/VolumeProfileSerializerTests.cs` | xUnit | 往復の完全一致。型情報に無いコンポーネントとパラメータが書き戻される |
| Runtime.Tests | `RenderPipeline/VolumeProfileLoaderTests.cpp` | doctest | エディタと同じ見本ファイル（`Tests/Data/Volume/`。D-TST-09）を読み、値が一致する |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 編集 → 保存 → 読み込みの往復で完全一致 | `VolumeProfileSerializerTests`: Profile を作ってパラメータを編集し、保存して読み込み直したものと、元のメモリ上の Profile、書いたファイルのバイト列を比べる。全パラメータ型（9 型。Vector4 は FR-PP-04 で足し、10 型にする。D-VOL-15。FR-PP-04 でこのテストも 10 型に広げる。D-VOL-16）と、型情報に無い項目を含める | `Build/test-log.txt` の xUnit の結果 |
| （補助）ランタイムが同じ値を読む | `VolumeProfileLoaderTests`: エディタが書いた見本ファイルを C++ で読み、値が一致する | `Build/test-log.txt` の doctest の結果 |
| （規約）全体 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01）
- 型情報の書き出しと Inspector 生成（FR-EDT-02）、メニュー・ツールバー・ステータスバー（FR-EDT-05。File の Save）、全編集操作の Undo / Redo（FR-EDT-08）
- C# の単体テスト（FR-TST-03）
- このあとの要件でつなぐもの: 接続中にエディタから届いた Profile（`SyncDoc`）で `VolumeProfile` を作り直す受け口（EditorLink。D-ENG-52）はシーン全体送信と差分同期（FR-EDT-14）、Texture の参照を GUID に替えるのは FR-INS-07（D-EDT-33）、シーンと一緒に書くことと終了時の保存確認はシーンの保存と読み込み（FR-EDT-09）、Ctrl+S は FR-EDT-07

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Texture のパラメータの値: FR-INS-07 まではファイルのパスで持ち、FR-INS-07 で GUID に替える（D-EDT-33。2026-11-23 に FR-PRJ-05 から改めた）。GUID にしたあとの値は C++ の `AssetRef`（GUID と fileID）で持ち、YAML は `{fileID, guid, type: 3}`（Texture 本体の fileID は 0）で書く。前の形のパスは、ランタイムが `AssetRegistry` で GUID に引き直し、引けなければ無参照とする（D-EDT-32 (2)）。
2. 型情報に無いコンポーネントやパラメータ: シーンと同じく（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の型情報の節）、保持して保存のときに書き戻す。
3. ファイルの形: D-ENG-59 で JSON（`schemaVersion`、`type`、`components`）から Unity と同じ YAML（上の表）に変えた。`.meta` のインポータは `NativeFormatImporter`（`mainObjectFileID: 11400000`。D-ENG-59。`.meta` は FR-PRJ-05 で作る）。

### 決めたこと（2026-11-22。D-ENG-61）

- パラメータは Unity と同じ `m_OverrideState` と `m_Value`。`components` には `m_` を付けない。114 の最上位の鍵は `MonoBehaviour:`。
- 値は Unity と同じ書き方（bool は 0 / 1、enum は整数、Color は `{r, g, b, a}`、Vector2 は `{x, y}`。Vector4 は `{x, y, z, w}`。D-VOL-15）。13_Volume §3.2 の「enum の表記」と「Color の形式」の書き方は、D-ENG-61 で置き換えた。
- オーバーライドの fileID は型名の UTF-8 の hash64 で、符号付きの 64 bit 整数で書く。

### 決めたこと（2026-11-22。D-ENG-62）

- Curve は Unity の AnimationCurve の形（`m_Curve`、キーの `time`、`value`、`inSlope`、`outSlope`、`m_PreInfinity`、`m_PostInfinity`。weighted は持たない）。float は最短の 10 進表記。利用者の回答（2026-11-22）:「全部おすすめでいいよ」。

### 実装で確かめること

- VYaml と rapidyaml が、Unity のタグ（`%TAG`、`!u!`）とアンカー（`&<fileID>`）を読み書きできるか（FR-ECS-06 で確かめた結果を使う）。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

1. File の Save とのつなぎ方: この要件で `DirtyAssetTracker.SaveAllCommand` を File メニューの Save（FR-EDT-05 で使えない状態で置いたもの）につなぎ、Save は未保存のアセットだけを書く形で使えるようになる。シーンも書くのは FR-EDT-09 の `SaveService`（そのときに Save の先を替える）。FR-EDT-05 の「Save は FR-EDT-09 まで使えない」は古い記述として、FR-EDT-05 の側を直した。impl/03 の実装（コミット ab2a1c1）に合わせた。

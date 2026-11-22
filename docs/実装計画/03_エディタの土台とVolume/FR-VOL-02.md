# FR-VOL-02 Volume Profile の保存と読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2、§3.2）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) 3.4 節、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 編集 → 保存 → 読み込みの往復で差分がない（完全一致。D-TST-04）。

### 作るファイルとクラス（名前と役割だけ）

Profile のファイルを書くのはエディタだけ（D-EDT-03、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)）。ランタイムは読むだけ。Texture のパラメータの値は、GUID と .meta（FR-PRJ-05）まではファイルのパスで持ち、FR-PRJ-05 で GUID に替える（D-VOL-11 と同じ）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Assets/VolumeProfileDocument.cs` | `SDEngine.Editor.Core.Assets.VolumeProfileDocument` | メモリ上の Profile。コンポーネントは型の名前とパラメータ（override と値）の汎用の入れ物で持ち、型情報で検証する（D-ECS-08 と同じ考え方）。型情報に無いコンポーネントとパラメータは保持し、保存のときに書き戻す。編集で未保存マーク（*）を付け、編集は Undo のコマンドで行う（FR-EDT-08） |
| Editor.Core | `Assets/VolumeProfileSerializer.cs` | `VolumeProfileSerializer` | `.volumeprofile` の JSON の読み書き。`schemaVersion`、`type`、`components`。enum はメンバー名の文字列、Color はリニアの float 4 つ、Vector2 は float 2 つ、Curve はキーの配列と `preWrap` / `postWrap`（§3.2）。float は往復で値が変わらない書き方にする |
| Editor.Core | `Assets/DirtyAssetTracker.cs` | `DirtyAssetTracker` | 未保存のアセットの一覧。保存のコマンドで、未保存の Profile をすべて書く。コマンドは File メニュー（FR-EDT-05）の Save につなぐ。Ctrl+S のキーは Unity 互換のショートカット（FR-EDT-07）でつなぐ |
| RenderPipeline | `Volume/VolumeProfileLoader.h/.cpp` | `LoadVolumeProfile()` | JSON（nlohmann/json）から `VolumeProfile` を作る。失敗は `Result` で返す。ここではファイルから読む |
| Editor.Tests | `Assets/VolumeProfileSerializerTests.cs` | xUnit | 往復の完全一致。型情報に無いコンポーネントとパラメータが書き戻される |
| Runtime.Tests | `RenderPipeline/VolumeProfileLoaderTests.cpp` | doctest | エディタと同じ見本ファイル（`Tests/Data/Volume/`。D-TST-09）を読み、値が一致する |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 編集 → 保存 → 読み込みの往復で完全一致 | `VolumeProfileSerializerTests`: Profile を作ってパラメータを編集し、保存して読み込み直したものと、元のメモリ上の Profile、書いたファイルのバイト列を比べる。全パラメータ型（9 型）と、型情報に無い項目を含める | `Build/test-log.txt` の xUnit の結果 |
| （補助）ランタイムが同じ値を読む | `VolumeProfileLoaderTests`: エディタが書いた見本ファイルを C++ で読み、値が一致する | `Build/test-log.txt` の doctest の結果 |
| （規約）全体 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01）
- 型情報の書き出しと Inspector 生成（FR-EDT-02）、メニュー・ツールバー・ステータスバー（FR-EDT-05。File の Save）、全編集操作の Undo / Redo（FR-EDT-08）
- C# の単体テスト（FR-TST-03）
- このあとの要件でつなぐもの: 接続中にエディタから届いた Profile（`SyncDoc`）で `VolumeProfile` を作り直す受け口（EditorLink。D-ENG-52）はシーン全体送信と差分同期（FR-EDT-14）、Texture の参照を GUID に替えるのは FR-PRJ-05、シーンと一緒に書くことと終了時の保存確認はシーンの保存と読み込み（FR-EDT-09）、Ctrl+S は FR-EDT-07

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Texture のパラメータの値: D-VOL-11 と同じく、FR-PRJ-05 まではファイルのパスで持ち、FR-PRJ-05 で GUID に替える。
2. 型情報に無いコンポーネントやパラメータ: シーンと同じく（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の型情報の節）、保持して保存のときに書き戻す。

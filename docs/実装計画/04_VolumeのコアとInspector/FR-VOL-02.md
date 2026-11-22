# FR-VOL-02 Volume Profile の保存と読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [04 Volume のコアと Inspector](../04_VolumeのコアとInspector.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2、§3.2）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) 3.4 節、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 編集 → 保存 → 読み込みの往復で差分がない（完全一致。D-TST-04）。

### 作るファイルとクラス（名前と役割だけ）

Profile のファイルを書くのはエディタだけ（D-EDT-03、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)）。ランタイムは読むだけ。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Assets/VolumeProfileDocument.cs` | `SDEngine.Editor.Core.Assets.VolumeProfileDocument` | メモリ上の Profile。コンポーネントは型の名前とパラメータ（override と値）の汎用の入れ物で持ち、型情報で検証する（D-ECS-08 と同じ考え方）。編集で未保存マーク（*）を付け、編集は Undo のコマンドで行う（FR-EDT-08） |
| Editor.Core | `Assets/VolumeProfileSerializer.cs` | `VolumeProfileSerializer` | `.volumeprofile` の JSON の読み書き。`schemaVersion`、`type`、`components`。enum はメンバー名の文字列、Color はリニアの float 4 つ、Curve はキーの配列と `preWrap` / `postWrap`（§3.2）。float は往復で値が変わらない書き方にする |
| Editor.Core | `Assets/DirtyAssetTracker.cs` | `DirtyAssetTracker` | 未保存のアセットの一覧。保存の操作（Ctrl+S）で、未保存の Profile をすべて書く |
| RenderPipeline（案。[FR-VOL-01](FR-VOL-01.md) の確認したいこと 1） | `Volume/VolumeProfileLoader.h/.cpp` | `LoadVolumeProfile()` | JSON（nlohmann/json）から `VolumeProfile` を作る。失敗は `Result` で返す。ヘッドレスではファイルから、接続中はエディタから届いたドキュメント（`SyncDoc`）から読む |
| Runtime.exe | `Runtime/Runtime/` の通信の受け口 | Profile のドキュメントの受け取り | 届いた Profile で `VolumeProfile` を作り直す |
| Editor.Tests | `Assets/VolumeProfileSerializerTests.cs` | xUnit | 往復の完全一致 |
| Runtime.Tests | `RenderPipeline/VolumeProfileLoaderTests.cpp` | doctest | エディタと同じ見本ファイル（`Tests/` の下に置く）を読み、値が一致する |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 編集 → 保存 → 読み込みの往復で完全一致 | `VolumeProfileSerializerTests`: Profile を作ってパラメータを編集し、保存して読み込み直したものと、元のメモリ上の Profile、書いたファイルのバイト列を比べる。全パラメータ型を含める | `Build/test-log.txt` の xUnit の結果 |
| （補助）ランタイムが同じ値を読む | `VolumeProfileLoaderTests`: エディタが書いた見本ファイルを C++ で読み、値が一致する | `Build/test-log.txt` の doctest の結果 |
| （規約）全体 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01）
- 型情報の書き出しと Inspector 生成（FR-EDT-02）、全編集操作の Undo / Redo（FR-EDT-08）、Unity 互換のショートカット（FR-EDT-07。Ctrl+S）、シーン全体送信と差分同期（FR-EDT-14。`SyncDoc`）
- C# の単体テスト（FR-TST-03）
- シーンと一緒に書くことと、終了時の保存確認に未保存のアセットを含めることは、シーンの保存と読み込み（FR-EDT-09）でつなぐ

### 確認したいこと（決まるまで作業の計画に書かない）

1. GUID と .meta（FR-PRJ-05）より前の、Texture のパラメータの値の持ち方（D-VOL-11 は Volume から Profile への参照だけを決めている）。おすすめ: D-VOL-11 と同じく、FR-PRJ-05 まではファイルのパスで持ち、FR-PRJ-05 で GUID に替える。
2. 型情報に無いコンポーネントやパラメータが Profile の JSON にあったときの扱い。おすすめ: シーンと同じく（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の型情報の節）、保持して保存のときに書き戻す。

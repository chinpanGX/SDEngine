# FR-VOL-04 無効な効果のパス省略

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2、D-VOL-08）、[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md)、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: 該当パスが RenderGraph に入らないことを確かめる。

要件: 効果が 0 のコンポーネント（`IsActive()` が false）は、そのパスごと飛ばす。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline（変更） | `RenderPipeline/Volume/VolumeComponent.h` | `VolumeComponent::IsActive()` | 効果が 0 かを返す仮想関数。既定は true。各オーバーライドが、URP の同じ VolumeComponent の `IsActive()` と同じ条件で上書きする（D-CNV-06。例: Bloom は Intensity > 0。拡張の Exposure は HDRP に合わせる） |
| RenderPipeline（変更） | `RenderPipeline/Volume/VolumeStack.h` | `VolumeStack::IsActive<T>()` | ブレンド後の値で、そのオーバーライドが効くかを返す。パスを足す側は、false なら `AddPass` を呼ばない |
| RenderPipeline（変更） | テスト用ダミーオーバーライド（FR-VOL-03） | — | `IsActive()` を持たせ、それに対応するテスト専用のパスを足す（この要件の確かめに使う） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/VolumePassSkipTests.cpp` | — | `IsActive()` が false のとき、対応するパスの名前が Render Graph の出力（FR-RG-06）に無いことを確かめる（カリングされたパスとして残ることも許さない） |

- Volume の置き場所は D-ENG-52 の (2)（`VolumeParameter` などは RenderPipeline、`Volume` コンポーネントは Scene）。
- 毎フレームの組み立てでヒープを確保しない（D-ENG-37）。
- このあとに作る効果（FR-PP-01〜07、FR-RND-07）は、パスを足すところでこの仕組みを使い、効果ごとに同じテストを足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 該当パスが RenderGraph に入らない | `VolumePassSkipTests`: テスト用ダミーオーバーライド（FR-VOL-03）の効果を 0 にした Profile と 0 でない Profile で 1 フレームを組み立て、テスト専用のパスの名前が Render Graph の出力にあるかを比べる。各効果の分は、その効果の要件でテストを足す | `Build/test-log.txt` の doctest の結果 |
| （規約）毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01）、テスト用ダミーオーバーライド（FR-VOL-03）
- Render Graph のパス登録（FR-RG-01）、不要パスのカリング（FR-RG-03）、Render Graph 情報のデバッガ連携（FR-RG-06）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- テスト用ダミーオーバーライド（FR-VOL-03）と、それに対応するテスト専用のパスで確かめる。各効果の分は、その効果の要件でテストを足す。
- 各オーバーライドの `IsActive()` は、URP の各 VolumeComponent の `IsActive()` と同じ条件にする（D-CNV-06。拡張の Exposure は HDRP に合わせる）。

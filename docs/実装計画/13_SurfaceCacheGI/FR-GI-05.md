# FR-GI-05 SCGI オーバーライドの項目

| 項目 | 内容 |
|---|---|
| まとまり | [13 Surface Cache GI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2、§3.5）、D-GI-05、D-VOL-03、D-TST-04、[40_検証](../../仕様書/品質/40_検証.md) §3.6、規約から作った。

### 受け入れ条件（仕様書のまま）

ブレンドは D-TST-04 の「Volume のブレンド（CPU）: 期待値との差 ≤ 1e-5」を使う（D-GI-05 のとおり GI オーバーライドは Volume のオーバーライドの 1 つなので、D-VOL-03 の式でブレンドされる）。Inspector に出ることは、

- (a) Reflection の出力に 9 項目（D-GI-05 の 8 項目 ＋ Patch Budget）の名前がそろう（集合の一致）、
- (b) Inspector の ViewModel に 9 項目が並ぶ（ViewModel テスト）、

で判定する。画面に出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。画素は比べない）で確かめる。

項目: State、Intensity、Quality、Size、Distance Fallback、Sample Count、Warm-up Sample Multiplier、Temporal Smoothing、拡張として Patch Budget。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h/.cpp`（変える） | `SDEngine::RenderPipeline::SurfaceCacheGlobalIllumination` | 9 項目をそろえる。項目は `VolumeParameter<T>`（FR-VOL-01）で持ち、型情報（Reflection）に名前を Unity と同じにして登録する（D-GI-05） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheSettings.h/.cpp` | `SDEngine::RenderPipeline::ResolveSurfaceCacheSettings()` | ブレンド後のオーバーライドと Quality プリセット（FR-GI-04）から、パスが使う値を決める |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.h/.cpp`（変える） | — | 毎フレーム VolumeStack から値を読み、キャッシュとパスに渡す。State が無効なら SCGI のパスを入れない（「無効な効果のパス省略」FR-VOL-04） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheOverrideTests.cpp` | — | ブレンドの CPU テスト（≤ 1e-5）と (a) |
| テスト | `Tests/Editor.Tests/SurfaceCacheOverrideViewModelTests.cs` | — | (b)。型情報から作った Inspector の ViewModel に 9 項目が並ぶ |
| テスト | `Tests/Editor.UiTests/SurfaceCacheOverrideUiTests.cs` | — | Volume の Inspector に 9 項目の要素がそろうことを FlaUI で確かめる（画素は比べない） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| ブレンド ≤ 1e-5 | `SurfaceCacheOverrideTests`: Global と Local の重なりで、各項目のブレンド後の値を D-VOL-03 の式の期待値と比べる | doctest の結果（`Build/test-log.txt`） |
| (a) Reflection の 9 項目 | 同じテストで、型情報の出力の項目名の集合が 9 項目と一致する | doctest の結果 |
| (b) ViewModel の 9 項目 | `SurfaceCacheOverrideViewModelTests` | xUnit の結果（`Build/test-log.txt`） |
| 画面に出る | `SurfaceCacheOverrideUiTests`（L2） | `Build/test-results.txt` の UI 自動化の行 |

### 先に要るもの

- SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04。Quality プリセット）
- Volume のコア（FR-VOL-01）、Volume の Inspector（FR-INS-06）、無効な効果のパス省略（FR-VOL-04）
- コンポーネントの型情報（Reflection）登録（FR-ECS-05）、型情報からの自動表示（FR-INS-03）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **各項目の型、範囲、既定値。** 仕様書には名前だけがある（Size の例 64 m は D-GI-03）。（おすすめ: 着手時に Unity 6.7 の SCGI の型と範囲と既定値を調べて合わせる。分からないものは §3.5 の Medium の値を既定にし、[実装で確定すること](../../仕様書/実装で確定すること.md) の行に記録する）
2. **Quality と、Size、Sample Count、Distance Fallback の欄の関係。** Quality が Low / Medium / High のときに、同じ値を持つ欄の値をどう扱うかが書かれていない。（おすすめ: Quality が Custom のときだけ欄の値を使い、ほかのときは §3.5 の表の値を使う。Inspector では、Custom でないときは欄を無効にする（型情報の `visibleIf` などで））
3. **Patch Budget の意味。** 拡張の項目としか書かれていない。容量（§3.5）とは別の項目と読める。（おすすめ: 1 フレームに Trace するパッチの数の上限）

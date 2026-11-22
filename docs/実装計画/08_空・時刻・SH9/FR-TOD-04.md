# FR-TOD-04 空気遠近

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表（空気遠近の行）、[12_描画](../../仕様書/描画/12_描画.md)（D-RND-06）から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 画像テスト（D-TST-04 の画像テスト行）。

### 作るファイルとクラス（名前と役割だけ）

方式は確認したいこと 1 で決める。下は、おすすめの案（Hillaire 2020 の Aerial Perspective の LUT）で進めるときの名前。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Sky/AerialPerspectivePasses.h/.cpp` | `AddAerialPerspectiveLutPass`、`AddAerialPerspectivePass` | カメラから見た距離ごとの透過率と散乱光を LUT に焼き、不透明の Scene Color に掛ける |
| RenderPipeline（変更） | 透明パス（パス 13） | — | 透明物にも同じ LUT を掛ける |
| シェーダ | `Sky/AerialPerspectiveLut.hlsl`、`Sky/AerialPerspective.hlsl` | — | 大気散乱の式は `Sky/AtmosphereCommon.hlsli`（FR-RND-05）を使う |
| Tests | `Tests/Runtime.Tests/RenderPipeline/AerialPerspectiveTests.cpp` | — | 40_検証 の「空気遠近（CPU の式との一致）≤ 2/255」（扱いは確認したいこと 2） |
| テストシーン | 確認したいこと 3 | — | 受け入れ条件 1 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）でテストシーンを描き、画像比較の CLI で候補と比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （40_検証 の行）CPU の式との一致 ≤ 2/255 | `AerialPerspectiveTests`: 距離と方向を変えた数点で、GPU の結果を読み戻し、CPU で同じ式を解いた値と比べる | `Build/test-log.txt` の doctest の結果 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- 大気散乱の空と環境光（FR-RND-05）
- 太陽の向きへの空・影・環境光の追従（FR-TOD-03）
- クラスタードライトと透明パス（FR-RND-03。透明物に掛けるため）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **空気遠近の方式。** 要件は「遠くの景色がかすむ表現」とだけ書き、D-RND-06 は Transmittance / Multi-scattering / Sky-View の 3 つの LUT だけを挙げる。おすすめ: Hillaire 2020 のカメラ空間の Aerial Perspective（3D の LUT。論文の値 32×32×32）を 4 つ目の LUT として足し、Deferred Lighting のあとの不透明と、透明パスに掛ける。決めたら 12_描画 の D-RND-06 の説明に足す（新しい D- として決定記録に足す）。
2. **40_検証 の「空気遠近（CPU の式との一致）≤ 2/255」の行を、判定に入れるか。** 要件の受け入れ条件は画像テストだけで、許容値の表にはこの行がある。おすすめ: 判定に入れる（許容値の表の確定した行なので）。入れるなら 17 の受け入れ条件にも書き足す。
3. **画像テストのシーン。** 仕様書にこの要件のシーンが無い。おすすめ: 遠くまで同じ箱を並べた新しいシーン `test_aerial_perspective` をテストシーンの一覧（FR-TST-04）に足す。中身は着手時に決め、40_検証 §3.8 に書く。

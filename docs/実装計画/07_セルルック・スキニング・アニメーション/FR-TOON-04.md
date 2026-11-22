# FR-TOON-04 トゥーンのアウトライン

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 とその注）、D-TOON-03、Q-TOON-05（アウトラインの法線）、D-RND-01 のパス 10 とパス表の注、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

幅モードごとの画像テスト（D-TST-04 の画像テスト行）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Toon/ToonOutlinePass.h/.cpp` | `SDEngine::RenderPipeline::ToonOutlinePass` | パス 10。裏面を法線方向に膨らませて描く追加パス（D-TOON-03）。トゥーンの RenderFeature（FR-TOON-03 の `ToonRenderFeature`）が登録する |
| シェーダ | `MToonOutline.hlsl` | `VSMain`、`PSMain` | outlineWidthMode（none / worldCoordinates / screenCoordinates）ごとの膨らませ方、幅テクスチャ（G チャンネル）、色、Lighting Mix |
| Asset | `Asset/Vrm/VrmImporter.cpp`（足す。条件つき） | — | ハードエッジで線が切れたときだけ、読み込み時に平均した法線を別の属性に焼く（Q-TOON-05。まずは頂点の法線を使う） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/OutlineWidthTests.cpp` | — | 幅モードごとの膨らませる量を、共通の式で CPU 参照と比べる |

- シェーダのファイルの置き場所は、[FR-RHI-02](../01_画面クリアと三角形/FR-RHI-02.md) の確認したいこと 3 で決まる。
- outlineWidthMode が none のマテリアルは、このパスで描かない。
- TAA でのにじみの扱い（暫定で特別な対策を入れず、コントラストを測って記録する）は、「TAA とジッタ」（FR-RND-06）のときに測る（§2 の注）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 幅モードごとの画像テスト | none / worldCoordinates / screenCoordinates の 3 つのモードで、ヘッドレス実行（FR-TST-01）で描き、候補と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）膨らませる量 | CPU のテストで、幅モードごとの頂点の移動量を式と比べる（L1） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- MToon のシェーディング（FR-TOON-02）、トゥーンの描画経路とアルファ（FR-TOON-03）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **アウトラインのパスがモーションベクトルを書くか。** 仕様書の中で食い違っている。[12_描画](../../仕様書/描画/12_描画.md) のパス表とその注は「Toon Outline（パス 10）は MV を書かない」とし、[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注は「アウトラインのパスも深度とモーションベクトルを書き、TAA の通常の近傍クランプで扱う」とする。どちらも 2026-11-21 の利用者の決定（X-12-09 と、16 の Q-TOON-04 の扱い）。おすすめ: 16 の注に合わせて「深度とモーションベクトルを書く」にし、12 のパス表と注を先に直す（にじみを TAA の通常の扱いで見るなら、MV が無いとアウトラインが履歴から外れる）。
2. **幅モードごとの画像テストの配置。** おすすめ: `test_toon` と同じモデルと配置で、マテリアルの outlineWidthMode だけを変えた 3 枚を描く。worldCoordinates と screenCoordinates の差が見えるよう、カメラの距離を 2 通りにする。

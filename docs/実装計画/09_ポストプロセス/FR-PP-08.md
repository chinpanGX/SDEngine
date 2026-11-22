# FR-PP-08 Unity / URP と同じパラメータ名と実行順

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-CNV-06、D-PP-01、§3.1、§3.2）から作った。「TAA と画面空間エフェクト」にまたがる（まとまりのファイルの補足）。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: 01 の「レビューで確かめる」に替えて、Unity URP 6.7 の Volume コンポーネントの項目名と、PP の実行順を `Tests/Data/urp_reference.json` に書き、Reflection の出力と、Uber パスの実行順の出力が、名前の集合と順序で完全一致する。
2. データファイルは、実装するエージェントが URP 6.7 のドキュメントから作り、出典の URL を付ける（途中で人に頼まない。D-PH-09）。
3. 最後の人の確認で、利用者がデータファイルの中身を見る。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Tests | `Tests/Data/urp_reference.json` | — | URP 6.7 の Volume コンポーネントの名前、項目名（比べる名前の形は確認したいこと 3）、PP の実行順。項目ごとに出典の URL |
| RenderPipeline | `RenderPipeline/PostProcess/PostProcessPass.h/.cpp`（変更） | `PostProcessPass::GetExecutionOrder()` | 効果の実行順を名前の並びで返す。テストが読む。毎フレームの処理とは別にし、呼んだときだけ作る |
| Tests | `Tests/Runtime.Tests/RenderPipeline/UrpReferenceTests.cpp` | — | 受け入れ条件 1。登録された VolumeComponent の型情報（FR-ECS-05 と同じ Reflection）の名前の集合と、`GetExecutionOrder()` の並びを、`urp_reference.json` と比べる |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 名前の集合と順序が完全一致 | `UrpReferenceTests`（doctest）。違ったら、足りない名前と余った名前、順序の違う位置をログに出す | `Build/test-log.txt` の doctest の結果 |
| 2. 出典の URL | `UrpReferenceTests` で、JSON の全項目に URL があることも確かめる | 同上 |
| 3. 利用者がデータファイルを見る | 最後の人の確認（[99_人の確認](../99_人の確認.md)）に、`Tests/Data/urp_reference.json` を見ることを挙げる | 人の確認の記録 |

- 「TAA と画面空間エフェクト」で作る効果（Depth of Field、Motion Blur、Panini Projection、Screen Space Lens Flare、ACES 2.0 / AgX）がそろうまでは、全部はそろわない。そのあいだの状態は確認したいこと 2。

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。§3.1 の LUT の順序の確認を含む）
- Bloom・レンズ系の効果（FR-PP-02）、Exposure（自動・物理カメラ）（FR-PP-03）、カラーグレーディング効果（FR-PP-04）
- 全部そろうのは、被写界深度とモーションブラー（FR-PP-05）、スクリーンスペース・レンズフレア（FR-PP-06）、ACES 2.0・AgX・HDR 出力（FR-PP-07）のあと
- コンポーネントの型情報（Reflection）登録（FR-ECS-05）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **URP に無いオーバーライドの扱い。** Exposure（D-PP-04。HDRP 相当の拡張）、Physically Based Sky、Screen Space Ambient Occlusion、Screen Space Reflection、Surface Cache Global Illumination（§3.3）は、URP 6.7 の PP の 18 種に入らない。そのまま比べると集合が合わない。おすすめ: JSON に「拡張」の欄を別に持ち、URP の 18 種（§3.2）との比較から外す。拡張の項目名は、それぞれの出典（HDRP のドキュメントなど）の URL を付ける。
2. **「ポストプロセス」の時点での状態。** おすすめ: JSON は最初から 18 種の全部で作り、テストも全部で比べる。「TAA と画面空間エフェクト」が終わるまでは、この要件を「実装済み・未検証」（理由: 残りの効果が未作成）にし、FR-PP-07 のあとに判定する。
3. **比べる名前の形と、LUT の中の順序を含めるか。** おすすめ: 名前は URP の C# のクラス名とフィールド名（例 `Bloom`、`intensity`）で比べる。実行順には、§3.1 で確かめた LUT ビルダーの中の順序も入れる（§3.1 は「FR-PP-08 が URP と同じ実行順を求めるため」と書く）。

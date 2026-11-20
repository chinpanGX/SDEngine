# walk_normal_002.vrma の帰属

| 項目 | 内容 |
|---|---|
| ファイル | `walk_normal_002.vrma`（18,468 バイト。1.0 秒、毎秒 30 フレーム、ループ） |
| 元のデータ | Bandai-Namco-Research-Motiondataset の `dataset-1_walk_normal_002.bvh` |
| 入手元 | https://github.com/BandaiNamcoResearchInc/Bandai-Namco-Research-Motiondataset |
| 著作権表示 | (c) 2022 Bandai Namco Research Inc.（元のリポジトリの README の表記: 「&copy; [2022] Bandai Namco Research Inc. All Rights Reserved」） |
| ライセンス | CC BY-NC 4.0（同じフォルダの `LICENSE.txt`。 https://creativecommons.org/licenses/by-nc/4.0/ ）。**非営利に限る** |
| 引用の依頼 | 元の README: 「If you use this dataset, please consider citing the paper」。論文は「Motion Capture Dataset for Practical Use of AI-based Motion Editing and Stylization」（ https://arxiv.org/abs/2306.08861 ） |
| 取得日 | 2026-11-20 |

## 加えた変更

- BVH から VRM Animation（`.vrma`）に変換した。
- レストの姿勢を T ポーズに組み直し、各フレームの回転を、その基準からの相対の回転に直した。
- joint_Root の移動を削除した（その場歩きにするため）。
- 単位をセンチメートルからメートルにした。

変換には、[Tools/AssetConvert](../../../Tools/AssetConvert/README.md) のスクリプトを使った。元の BVH も、そこに置いてある。同じスクリプトで、同じ `.vrma` を作り直せる（バイト単位で一致することを確認した）。

資材のクレジットの一覧は、リポジトリ直下の [README.md](../../../README.md) にある。

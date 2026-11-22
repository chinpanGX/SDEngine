# FR-ANIM-02 Animator コンポーネントとボーン更新

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2 とその注、§4 の S-16）、D-ANIM-01、D-ANIM-04、Q-ANIM-02〜04、Q-ANIM-06、FR-ECS-07、D-ECS-09（「再生中だけ」のシステム）、D-EDT-14、D-TST-09、D-ENG-59、[coding-style](../../rules/coding-style.md)、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

(1) 時間 t でのボーンの姿勢が CPU 参照値（double で計算）と一致する: ローカル回転のクォータニオン（q と −q は同じとみなす）が成分ごとに ≤ 1e-5、移動が ≤ 1e-5 m（D-TST-04 の「Volume のブレンド（CPU）」と同じ種類）。(2) デモのキャラクター（レストに回転を持つ）に歩行を当て、時刻 t の各 Humanoid ボーンのローカル回転が、VRM Animation の仕様の変換式で double で求めた値と ≤ 1e-5。Hips の位置が `.vrma` の値 × (モデルの腰の高さ / `.vrma` のレストの腰の高さ) と ≤ 1e-5 m（2026-11-20 の実測で 0.9081 / 0.9399。テストの中でファイルから計算し、数値を埋め込まない）。(3) ループ: 歩行で t = 1.0 と t = 0 の姿勢が一致し、t = 1.0 + ε が t = ε と一致する。(4) 時間を固定した画像テスト `test_animation_pose`（D-TST-04 の画像テスト行）。(5) 足が地面に着くか: 上の式どおりで進め、`test_animation_pose` で足の最下点の高さを測って記録する。暫定値（案）で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。ずれが大きければ、変換スクリプト（`Tools/AssetConvert/`）の当てはめを直す

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/Components/Animator.h` | `SDEngine::Scene::Animator` | Clips（`.vrma` のアセット参照の一覧）、Current Clip（`int32_t`、0 始まり、既定 0）、Speed（float、既定 1.0、0 以上）、Loop（bool、既定 true）。型情報を登録する（FR-ECS-05） |
| Scene | `Scene/Components/AnimatorPlaybackState.h` | `SDEngine::Scene::AnimatorPlaybackState` | 再生位置を持つ、ランタイム専用のコンポーネント。型情報に載せず、保存しない。停止でシーンを送り直すときに消える（D-EDT-14） |
| Scene | `Scene/Systems/AnimatorSystem.h/.cpp` | `SDEngine::Scene::AnimatorSystem` | 「再生中だけ」のシステム（D-ECS-09）。経過時間 × Speed で `AnimatorPlaybackState` の再生位置を進め、今のクリップ 1 本をループ再生して、ボーンの Transform を毎フレーム書き換える（D-ANIM-01、D-ANIM-04）。停止中はシーンに保存したポーズのまま（Q-ANIM-04）。毎フレームのヒープ確保をしない（D-ENG-37） |
| Scene | `Scene/Animation/ClipSampler.h/.cpp` | `SDEngine::Scene::SampleClip()` | 再生位置 t の姿勢を求める。len は全チャンネルのキーの時刻の最大値。Loop のときは t mod len（len ちょうどは 0）。最後と最初のキーが同じクリップでも同じ姿勢を 2 回描かない。Loop でないときは len で止める |
| Scene | `Scene/Animation/HumanoidRetarget.h/.cpp` | `SDEngine::Scene::RetargetHumanoid()` | `B.LocalRotation = L · W⁻¹ · NormalizedLocalRotation · W` でモデルのレストの回転を吸収し、Hips の位置に（モデルの腰の高さ / `.vrma` のレストの腰の高さ）を掛ける（Q-ANIM-06） |
| Runtime.exe | `Runtime/Runtime/main.cpp`（足す） | — | ヘッドレス実行（FR-TST-01）で Animator の再生位置を固定する引数 `--animation-time <秒>`。再生はせず、その時刻の姿勢を 1 回当てて描く |
| Editor.Core | `Editor.Core/Inspector/AnimatorInspectorViewModel.cs` | `AnimatorInspectorViewModel` | S-16 の Animator。Clips は Unity の配列の見せ方（要素の数、要素ごとのアセット参照の欄、「+」と「−」。並べ替えは作らない） |
| テスト | `Tests/Runtime.Tests/Scene/ClipSamplerTests.cpp` | — | 受け入れ条件 (1)、(3) |
| テスト | `Tests/Runtime.Tests/Scene/HumanoidRetargetTests.cpp` | — | 受け入れ条件 (2)。腰の高さはテストの中でファイルから計算する |
| テスト | `Tests/Editor.Tests/Inspector/AnimatorInspectorViewModelTests.cs` | — | Clips の「+」「−」と既定値。再生位置が Inspector に出ないこと |
| テストシーン | `Tests/Scenes/test_animation_pose.scene` | — | 同梱のモデルに歩行を当てた Animator。`--animation-time 0.5` で歩行の t = 0.5 秒の姿勢を描く |

- 範囲の外の Current Clip の扱いと、再生中のクリップの切り替えは「再生中のクリップの切り替え」（FR-ANIM-04。「再生中の操作」で作る）で作る。
- 補間は位置が線形、回転が球面線形（Q-ANIM-02）。
- `--animation-time` は D-EDT-16 の引数の一覧に無いので、[40_検証](../../仕様書/品質/40_検証.md) の FR-TST-01 の引数に足してから作る。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) 姿勢が CPU 参照値（double）と一致 | 時刻の並びで、float の実装の結果と double の参照を比べる（q と −q は同じとみなす。L1） | `Build/test-results.txt` の該当行と、最大誤差 |
| (2) 変換式と腰の倍率 | 同梱のモデルに歩行を当て、各 Humanoid ボーンの回転と Hips の位置を double の式と比べる（L1） | `Build/test-results.txt` の該当行と、計算した倍率 |
| (3) ループ | t = 1.0 と t = 0、t = 1.0 + ε と t = ε の姿勢を比べる（L1） | `Build/test-results.txt` の該当行 |
| (4) `test_animation_pose` の画像テスト | ヘッドレス実行（FR-TST-01）で `--animation-time 0.5` を付けて描き、候補（`Tests/Images/test_animation_pose.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| (5) 足の最下点の高さ | `test_animation_pose` の姿勢で足のボーン（または変形後の頂点）の最下点の高さを測り、記録する（暫定値） | 測った値の記録（[実装で確定すること](../../仕様書/実装で確定すること.md) に渡す） |

### 先に要るもの

- アニメーションクリップの読み込み（FR-ANIM-01）、スキニング（glTF の skin 変形）（FR-TOON-05）、ポーズの編集と保存（FR-TOON-06）
- 再生と停止（FR-TIME-02）、経過時間と Time Scale（FR-TIME-03）
- アセット参照フィールドの割り当て（FR-INS-07）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_animation_pose` は歩行の t = 0.5 秒にする。ヘッドレス実行（FR-TST-01）に、Animator の再生位置を固定する引数を足す（再生はせず、その時刻の姿勢を 1 回当てて描く）。
2. 再生位置は、型情報に載せない、ランタイム専用の別のコンポーネントに持ち、停止でシーンを送り直すときに消える形にする。

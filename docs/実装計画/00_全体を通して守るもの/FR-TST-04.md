# FR-TST-04 テストシーンの一覧

| 項目 | 内容 |
|---|---|
| まとまり | [00 全体を通して守るもの](../00_全体を通して守るもの.md) |
| 仕様書 | [40_検証](../../仕様書/品質/40_検証.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[40_検証](../../仕様書/品質/40_検証.md) §2、§3.4、§3.8）、D-TST-05、D-TST-09、D-TST-11、D-GI-11、D-PH-09、D-ENG-59 から作った。

要件: テストシーンは D-TST-05 の一覧（§3.8）に、`test_placement`、`test_toon`、`test_skinning_pose`、`test_time_of_day`、`test_animation_pose`、`test_clustered_lights`、`test_shadows`、`test_sky` を加えたもの。機能を足すたびに、その機能のテストシーンを足す。

### 受け入れ条件（仕様書のまま）

1. シーンごとに golden がある。承認前は候補がある（U-03-4）。候補と golden は `Tests/Images/manifest.json` の承認の状態（`approved`）で区別する（§3.4）。

### 作るファイルとクラス（名前と役割だけ）

| 場所 | 名前 | 役割 |
|---|---|---|
| `Tests/Images/manifest.json` | マニフェスト | テストシーンの一覧の正（決めたことの 2）。画像ごとに、承認の状態（`approved`）、作ったときの GPU 名とドライバの版を持つ（§3.4） |
| `Tests/Images/<シーン名>.png` | 候補と golden の画像 | 承認前は候補、承認後は golden。どちらも Git に入れる（決めたことの 3、D-TST-09）。最初の 1 枚 `test_triangle.png` は「三角形の描画」（FR-RHI-02）が書く（D-TST-11） |
| `Tests/Scenes/<シーン名>.scene` | テストシーンのファイル | §3.8 の 2 つの表のシーン。中身は Unity と同じ YAML（D-ENG-59）。シーンのファイルを読み書きできるようになるまで（「エディタ側のデータ保持」FR-ECS-06、「シーンの保存と読み込み」FR-EDT-09。03）は、Runtime.exe の中に C++ で組み立てたシーンの表を持ち、ヘッドレス実行が名前で選ぶ（決めたことの 1、D-TST-09、D-ENG-59） |
| `Tests/Data/<機能>/` | シーンが使うデータ | C++ と C# で共有するテスト用のデータ（D-TST-09）。Sponza は `Tools/GetSponza.ps1` で `Tests/Data/Sponza/` に取り、Git に入れない |
| `Tests/RunTests.bat` の L2 | テストシーンを回す節 | マニフェストの項目ごとに `Runtime.exe --scene <名前> --compare <候補>` で描いて比べる（FR-TST-01）。承認待ちの数を結果に出すが FAIL にしない。GPU かドライバが違えば「GOLDEN-STALE」と出す（§3.4、NFR-03） |
| マニフェストの検査（L1。doctest） | 一覧の揃いの検査 | マニフェストの項目と `Tests/Images/` の画像が 1 対 1 で揃い、各項目に `approved`、GPU 名、ドライバの版がある。シーンのファイルができたあとは、`Tests/Scenes/` のファイルとも 1 対 1 で揃うことを確かめる。揃わなければ FAIL |

- シーンのファイルができるまでは、マニフェストにあって C++ の表に無いシーンは、L2 のヘッドレス実行が終了コード 2（シーンが無い）で FAIL にする。
- Sponza が無いときは、`test_sponza` を理由付きの `[SKIP]` にする（D-TST-09）。

シーンと、それを足す機能（§3.8 の表と各仕様書から）:

| シーン | 足す機能 |
|---|---|
| `test_triangle` / `test_textured_quad` | RenderHardwareInterface の基本（「三角形の描画」FR-RHI-02、「bindless とテクスチャ読み込み」FR-RHI-04） |
| `test_sponza` | 総合（影・IBL・GI・PP）。Sponza は `Tools/GetSponza.ps1` で取得し、Git に入れない（[43_資材](../../仕様書/キャラクター/43_資材.md) §3、D-TST-09） |
| `test_furnace`、`test_cornell_box` | エネルギー保存（リファレンス・パストレーサの furnace のテストにも使う。D-GI-11）、GI の色の回り込みとパストレーサとの比較 |
| `test_volume_blend`、`test_pp_<effect>` | Volume のブレンド、ポストプロセスのエフェクト単体 |
| `test_clustered_lights`、`test_shadows` | 「クラスタードライトと透明パス」（FR-RND-03）、「影（CSM・シャドウアトラス）」（FR-RND-04） |
| `test_sky`、`test_time_of_day` | 「大気散乱の空と環境光」（FR-RND-05）、「太陽の向きへの空・影・環境光の追従」（FR-TOD-03） |
| `test_toon`、`test_skinning_pose`、`test_animation_pose` | セルルック、スキニング、「Animator コンポーネントとボーン更新」（FR-ANIM-02） |
| `test_placement` | 配置（[28_配置](../../仕様書/エディタ/28_配置.md)） |

- `test_placement`、`test_toon`、`test_skinning_pose`、`test_clustered_lights`、`test_shadows`、`test_sky` の中身は、それぞれの機能を作り始めるときに決める（§2 の注。Q-TST-03）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. シーンごとに golden（承認前は候補）がある | マニフェストの検査（L1）が、項目と画像（シーンのファイルができたあとはシーンのファイルも）が 1 対 1 で揃うことを確かめる。L2 が各シーンを描いて比べる | `Build/test-results.txt` の L1 と L2 の行、承認待ちの数の行 |
| 1. 候補と golden を `approved` で区別する | マニフェストの検査が、各項目に `approved` があることを確かめる。最後の人の確認（[99](../99_人の確認.md)）で利用者が承認すると `true` になる | `Tests/Images/manifest.json` |

### いつから、どう守り続けるか

- 始まり: 「三角形の描画」（FR-RHI-02。01）が `Tests/Images/test_triangle.png` を書き、「ヘッドレス実行と画像比較 CLI」（FR-TST-01。01）が、マニフェスト、マニフェストの検査、L2 の節を作る。最初のシーンは `test_triangle`。
- シーンのファイル（FR-ECS-06、FR-EDT-09。03）ができたら、C++ の表のシーンを `Tests/Scenes/<シーン名>.scene`（D-ENG-59）に置き換え、検査に `Tests/Scenes/` との揃いを足す。
- 続け方: 描画が変わる要件を作るたびに、その要件の作業の計画で、足すシーンを決めて足す（D-TST-05）。マニフェストの検査が、足し忘れた画像を FAIL にする。
- golden の承認は、すべて作り終えたあとにまとめて行う（D-PH-09）。それまでは候補との差で判定して進む。

### 先に要るもの

- 「三角形の描画」（FR-RHI-02。01）、「ヘッドレス実行と画像比較 CLI」（FR-TST-01。01）。
- シーンをファイルで持つには、「エディタ側のデータ保持」（FR-ECS-06。03）と「シーンの保存と読み込み」（FR-EDT-09。03）のシーンのファイル（D-ENG-59 の YAML）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. テストシーンは `Tests/Scenes/<シーン名>.scene` に置く（D-ENG-59 で `<シーン名>.json` から変えた）。シーンのファイル（FR-ECS-06、FR-EDT-09。03）ができるまでは、ヘッドレス実行が名前で選ぶ、Runtime.exe の中に C++ で組み立てたシーンにする（D-TST-09、FR-TST-01 の作業の計画と揃える）。
2. 一覧の正はマニフェスト。テストシーンのファイル（とそれまでの C++ の表）と、マニフェストの項目と画像が 1 対 1 で揃うことを L1（と L2 の終了コード）で確かめる。
3. 候補も golden も `Tests/Images/` に置いて Git に入れる（D-TST-09）。承認は `approved` を変えるだけにする。

# FR-TOD-03 太陽の向きへの空・影・環境光の追従

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2、Q-TOD-03、Q-TOD-04、Q-TOD-07、D-TOD-03、D-TOD-04）、D-TST-09、D-ENG-59、D-EDT-16、[12_描画](../../仕様書/描画/12_描画.md)（D-RND-06）、[40_検証](../../仕様書/品質/40_検証.md) §3.8 から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 時刻 4 パターンの画像テスト（`test_time_of_day`。時刻は固定。Q-TOD-07）。
2. 時刻は 0.0 / 0.25 / 0.5 / 0.75（真夜中、日の出、南中、日の入り。FR-TOD-02 の CPU テストと同じ値）。
3. 画像テストの許容値は D-TST-04。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Sky/SunState.h/.cpp` | `SDEngine::RenderPipeline::SunState` | 太陽の向きと照度。前のフレームと比べて動いたかを判定し、環境キューブを作り直す契機にする（D-RND-06） |
| RenderPipeline（変更） | `RenderPipeline/Sky/EnvironmentCube.h/.cpp` | `EnvironmentCube` | 太陽が動き続けるときは、環境キューブの作り直しを数フレームに分け、1 フレームに 1 面ずつ（6 フレームで 1 周）更新する（Q-TOD-03。パスの GPU 時間を見て変える）。面がそろったら鏡面プリフィルタと SH9 を作り直す |
| RenderPipeline（変更） | 空の LUT のパス | — | 空の LUT は毎フレーム更新する（Q-TOD-03。FR-RND-05 で作ったもの） |
| RenderPipeline（変更） | 影 | — | CSM が太陽の向きに追従することを確かめる（FR-RND-04 の Directional Light の向きを使う） |
| Runtime.exe（変更） | `RenderExtractSystem`（FR-ECS-04） | — | 空・影・環境光の太陽は、Lighting の Sun Source のライト（空なら最も明るい Directional Light。`ResolveSunLight`）。Time Of Day が回したライトがそれと同じなら、時刻に追従する（D-TOD-04） |
| Scene（変更） | `Scene/Lighting/SunLight.h/.cpp` | `CheckSunSourceMismatch` | Lighting の Sun Source と Time Of Day の Sun Source が別のライトを指すときに、Console に警告を 1 回出す（D-TOD-04） |
| Tests | `Tests/Runtime.Tests/Scene/SunLightTests.cpp`（変更） | — | 2 つが別のライトを指すときに警告が 1 回だけ出る（CPU） |
| テストシーン | `Tests/Scenes/test_time_of_day_000.scene`、`_025`、`_050`、`_075`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1。`test_sky` と同じ地面とカメラに、影が見える箱を 1 つ足し、Time Of Day の時刻だけを替える。4 パターンはシーンファイルを分けて与える（ヘッドレス実行の CLI を広げない）。時刻は固定し、再生しない（Q-TOD-07） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1〜3. 時刻 4 パターンの画像テスト | ヘッドレス実行（FR-TST-01）で 4 つのシーンを `--compare <候補>` で描き、候補と比べる（D-TST-04 の画像テストの行）。画像は、環境キューブの全面がそろってから撮る（`--frames` で 6 フレーム以上。D-EDT-16） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （関連）Sun Source の食い違いの警告 | `SunLightTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）夜の環境光 | 真夜中（0.0）の画像と、SH9 の環境光の値を記録する（扱いは「確認したいこと」の 1） | `Build/test-log.txt` の記録 |
| （関連）面を分けた更新 | 時刻を毎フレーム進めたとき、1 フレームで作り直す面が一部だけであることを、Rendering Debugger のパスごとの GPU 時間（FR-DBG-03）で見て記録する（合否には入れない） | `Build/test-log.txt` の記録 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- 大気散乱の空と環境光（FR-RND-05）、影（CSM・シャドウアトラス）（FR-RND-04）
- Time Of Day コンポーネント（FR-TOD-01）、時刻による太陽の向きの決定（FR-TOD-02）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- `test_time_of_day` の中身: `test_sky` と同じ地面とカメラに、影が見える箱を 1 つ足し、Time Of Day の時刻だけを替える。4 パターンはシーンファイルを分けて与える。40_検証 §3.8 に書く（仕様書の変更）。
- 1 フレームに更新する面は 1 面（6 フレームで 1 周）から始め、パスの GPU 時間を見て変える。
- 空・影・環境光は Lighting の Sun Source のライトを使い、Time Of Day の Sun Source と別のライトを指すときは Console に警告を 1 回出す（D-TOD-04）。

### 確認したいこと（利用者に聞く）

1. **夜の「弱い環境光」の出し方（Q-TOD-04）。** 太陽が地平線の下にあると、大気散乱だけでは環境光がほぼ 0 になる。それまでは特別な仕組みを足さず大気散乱の結果のままにし、真夜中（0.0）の画像と環境光の値を記録して、最後の人の確認で聞く。

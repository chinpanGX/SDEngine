# FR-VOL-01 Volume のコア

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2、§3）、決定記録、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. CPU テスト: Global と Local の重なり、priority（同じ priority は登録順）、weight、blendDistance（カメラの位置から測る。形状までの距離は Transform の回転と拡大も含めて測る。D-VOL-12）、override の有無、カメラの Volume Mask と Volume の Layer による絞り込み、有効チェックを外した Volume が効かないこと（誤差 ≤ 1e-5。[13_Volume](../../仕様書/描画/13_Volume.md) §3.2）。

### 作るファイルとクラス（名前と役割だけ）

置き場所は D-ENG-52 の (2): `VolumeParameter`〜`VolumeManager` は RenderPipeline、`Volume` のコンポーネントは Scene。Scene から RenderPipeline への受け渡しは、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）まで Runtime.exe が行う。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `Volume/VolumeParameter.h/.cpp` | `SDEngine::RenderPipeline::VolumeParameter<T>` と D-VOL-02 の 9 型（Float、ClampedFloat、MinFloat、Color、Bool、Enum、Texture、Curve、Vector2。Vector2 は D-VOL-12） | 値と override の状態を持つ。`Interp(from, to, t)` は D-VOL-04（float、Color、Vector2 は lerp、bool / enum / texture / curve は t > 0 で置き換え。Curve は D-VOL-12） |
| RenderPipeline | `Volume/VolumeComponent.h/.cpp` | `VolumeComponent`、自己登録のマクロ、`VolumeComponentRegistry` | オーバーライドの基底（active、パラメータの一覧、`IsActive()`）。C++ のマクロで自己登録する（D-EDT-09）。登録にはカテゴリ（D-VOL-10）を持たせる |
| RenderPipeline | `Volume/VolumeProfile.h/.cpp` | `VolumeProfile` | コンポーネントの集まり（型ごとに 1 つ）。追加、取得、削除 |
| RenderPipeline | `Volume/VolumeStack.h/.cpp` | `VolumeStack` | 登録された全型のブレンド後の値。カメラごとに 1 つ持つ（§3.2） |
| RenderPipeline | `Volume/VolumeInput.h` | `VolumeInput` | Scene に依存しない、Volume 1 つ分の入力（Mode、形状と大きさ、ワールド行列、Blend Distance、Weight、Priority、Layer、有効、Profile、登録順） |
| RenderPipeline | `Volume/VolumeManager.h/.cpp` | `VolumeManager` | `VolumeInput` の列と Default Profile から、D-VOL-03 のブレンドを行う（安定ソート、Volume Mask と Layer の絞り込み、Box / Sphere までの最短距離）。毎フレーム通るので、定常状態でヒープを確保しない（NFR-11） |
| Scene | `Components/Volume.h/.cpp` | `SDEngine::Scene::Volume` | ECS のコンポーネント（D-VOL-05: Mode、Blend Distance、Weight、Priority、Profile、Local の形状 Box / Sphere）。Box は `center` と `size`（既定 1, 1, 1）、Sphere は `center` と `radius`（既定 0.5）をローカル空間で持つ（D-VOL-12）。Profile はパスで指す（D-VOL-11）。型情報を登録する（FR-ECS-05） |
| Scene | 既存の Camera のコンポーネント | Volume Mask のフィールド | LayerMask。既定は全 Layer（§3.2） |
| Runtime.exe | `Runtime/Runtime/VolumeInputBuilder.h/.cpp` | `BuildVolumeInputs()` | 毎フレーム、ECS の `Volume` と Layer とワールド行列を `VolumeInput` の列にして `VolumeManager` に渡す。FR-ECS-04 で、描画データの取り出しのシステムに移す |
| Runtime.Tests | `RenderPipeline/VolumeParameterTests.cpp`、`RenderPipeline/VolumeBlendTests.cpp` | doctest | 受け入れ条件の各項目。期待値は D-VOL-03 の式を手で計算した値 |

- Default Profile は、仕組み（`VolumeManager` に渡すと、ブレンドの手順 1 で使う）だけを作り、テスト用の Profile で確かめる。欄は Render Pipeline Asset の Inspector（FR-INS-09）、中身は PP パイプラインの骨格と基本トーンマップ（FR-PP-01）と Exposure（自動・物理カメラ）（FR-PP-03）で入れる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| Global と Local の重なり、priority、weight、blendDistance | `VolumeBlendTests`。`test_volume_blend`（D-TST-05）と同じ配置を CPU で組み、ブレンド後の値を式の期待値と 1e-5 以内で比べる。blendDistance は、カメラが形状の内側、ブレンド範囲、範囲の外の 3 か所。回転と拡大を入れた Box と Sphere でも距離を確かめる（D-VOL-12） | `Build/test-log.txt` の doctest の結果 |
| 同じ priority は登録順 | 同じ priority の 2 つを登録順を変えて登録し、後に登録した方が勝つ | 同上 |
| override の有無 | override が外れたパラメータが、前の値のまま残る | 同上 |
| Volume Mask と Layer の絞り込み | カメラの Volume Mask に含まれない Layer の Volume が効かない | 同上 |
| 有効チェックを外した Volume | コンポーネントの有効チェック（`enabled`。D-EDT-17）を外した Volume が効かない | 同上 |
| （補助）Curve と Vector2 の補間 | Curve は t > 0 で置き換わり、Vector2 は lerp になる（D-VOL-12） | 同上 |
| （規約）全体 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- エンティティとコンポーネントの構造（FR-ECS-01）、コンポーネントの型情報（Reflection）登録（FR-ECS-05）、親子関係と Transform システム（FR-ECS-02。形状までの距離にワールド行列を使う）
- Inspector のヘッダ（FR-INS-01。Layer の既定値）、コンポーネントの折りたたみヘッダと行（FR-INS-02。有効チェック）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Camera のコンポーネント）
- C++ の単体テスト（FR-TST-02）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 層: D-ENG-52 のとおり、`VolumeParameter`〜`VolumeManager` は RenderPipeline、`Volume` は Scene。Runtime.exe が毎フレーム、Scene に依存しない `VolumeInput` にして渡し、FR-ECS-04 で描画データの取り出しのシステムにまとめる。
2. Box / Sphere の大きさ: D-VOL-12 のとおり、Box は `center` と `size`（既定 1, 1, 1）、Sphere は `center` と `radius`（既定 0.5）。距離は Transform の回転と拡大を含めて測る。
3. Curve の補間: D-VOL-12 のとおり、t > 0 で置き換える。カラーグレーディング効果（FR-PP-04）で Unity との差を見直す。
4. Default Profile: FR-VOL-01 では仕組みだけを作り、テスト用の Profile で確かめる。欄は FR-INS-09、中身は FR-PP-01 と FR-PP-03 で入れる。
5. Vector2: おすすめの案（あとで足す）は D-VOL-12 とぶつかるので、D-VOL-12 に従い、FR-VOL-01 で 9 型目として作る。

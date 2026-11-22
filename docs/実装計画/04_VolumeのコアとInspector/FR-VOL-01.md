# FR-VOL-01 Volume のコア

| 項目 | 内容 |
|---|---|
| まとまり | [04 Volume のコアと Inspector](../04_VolumeのコアとInspector.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2、§3）、決定記録、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. CPU テスト: Global と Local の重なり、priority（同じ priority は登録順）、weight、blendDistance（カメラの位置から測る）、override の有無、カメラの Volume Mask と Volume の Layer による絞り込み、有効チェックを外した Volume が効かないこと（誤差 ≤ 1e-5。[13_Volume](../../仕様書/描画/13_Volume.md) §3.2）。

### 作るファイルとクラス（名前と役割だけ）

ライブラリの割り当ては [project-structure](../../project-structure.md) §8 の「今の案」（Volume フレームワークは RenderPipeline）で書いた。決まるまでは案（確認したいこと 1）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline（案） | `Volume/VolumeParameter.h/.cpp` | `SDEngine::RenderPipeline::VolumeParameter<T>` と D-VOL-02 の 8 型（Float、ClampedFloat、MinFloat、Color、Bool、Enum、Texture、Curve） | 値と override の状態を持つ。`Interp(from, to, t)` は D-VOL-04（float と Color は lerp、bool / enum / texture は t > 0 で置き換え） |
| RenderPipeline（案） | `Volume/VolumeComponent.h/.cpp` | `VolumeComponent`、自己登録のマクロ、`VolumeComponentRegistry` | オーバーライドの基底（active、パラメータの一覧、`IsActive()`）。C++ のマクロで自己登録する（D-EDT-09）。登録にはカテゴリ（D-VOL-10）を持たせる |
| RenderPipeline（案） | `Volume/VolumeProfile.h/.cpp` | `VolumeProfile` | コンポーネントの集まり（型ごとに 1 つ）。追加、取得、削除 |
| RenderPipeline（案） | `Volume/VolumeStack.h/.cpp` | `VolumeStack` | 登録された全型のブレンド後の値。カメラごとに 1 つ持つ（§3.2） |
| RenderPipeline（案） | `Volume/VolumeManager.h/.cpp` | `VolumeManager` | Volume の登録順の記録、Default Profile、D-VOL-03 のブレンド（安定ソート、Volume Mask と Layer の絞り込み、Box / Sphere までの最短距離）。毎フレーム通るので、定常状態でヒープを確保しない（NFR-11） |
| Scene | `Components/Volume.h/.cpp` | `SDEngine::Scene::Volume` | ECS のコンポーネント（D-VOL-05: Mode、Blend Distance、Weight、Priority、Profile、Local の形状 Box / Sphere）。Profile はパスで指す（D-VOL-11）。型情報を登録する（FR-ECS-05） |
| Scene | 既存の Camera のコンポーネント | Volume Mask のフィールド | LayerMask。既定は全 Layer（§3.2） |
| Runtime.Tests | `RenderPipeline/VolumeParameterTests.cpp`、`RenderPipeline/VolumeBlendTests.cpp` | doctest | 受け入れ条件の各項目。期待値は D-VOL-03 の式を手で計算した値 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| Global と Local の重なり、priority、weight、blendDistance | `VolumeBlendTests`。`test_volume_blend`（D-TST-05）と同じ配置を CPU で組み、ブレンド後の値を式の期待値と 1e-5 以内で比べる。blendDistance は、カメラが形状の内側、ブレンド範囲、範囲の外の 3 か所 | `Build/test-log.txt` の doctest の結果 |
| 同じ priority は登録順 | 同じ priority の 2 つを登録順を変えて登録し、後に登録した方が勝つ | 同上 |
| override の有無 | override が外れたパラメータが、前の値のまま残る | 同上 |
| Volume Mask と Layer の絞り込み | カメラの Volume Mask に含まれない Layer の Volume が効かない | 同上 |
| 有効チェックを外した Volume | コンポーネントの有効チェック（§3.2 の `enabled`）を外した Volume が効かない | 同上 |
| （規約）全体 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- エンティティとコンポーネントの構造（FR-ECS-01）、コンポーネントの型情報（Reflection）登録（FR-ECS-05）、親子関係と Transform システム（FR-ECS-02。形状までの距離にワールド行列を使う）
- Inspector のヘッダ（FR-INS-01。Layer の既定値）、コンポーネントの折りたたみヘッダと行（FR-INS-02。有効チェック）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Camera のコンポーネント）
- C++ の単体テスト（FR-TST-02）

### 確認したいこと（決まるまで作業の計画に書かない）

1. Volume フレームワークの層（[project-structure](../../project-structure.md) §8 で未決）。おすすめ: `VolumeParameter`〜`VolumeManager` は RenderPipeline、`Volume` のコンポーネントは Scene に置き、Runtime.exe が毎フレーム、Volume のコンポーネントと Layer とワールド行列を、Scene に依存しない入力の構造体にして `VolumeManager` に渡す。ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）で、この受け渡しを Presentation の段階のシステムにまとめる。
2. Box / Sphere の大きさを表すフィールド（D-VOL-05 は形状の種類だけを決めている）。おすすめ: Unity の BoxCollider / SphereCollider と同じく、Box は `center` と `size`（既定 1, 1, 1）、Sphere は `center` と `radius`（既定 0.5）をローカル空間で持ち、距離は Transform の回転と拡大を含めて測る。
3. Curve の補間（D-VOL-04 に Curve が無い）。おすすめ: t > 0 で置き換える（texture と同じ）で始め、カラーグレーディング効果（FR-PP-04）の Color Curves を作るときに、Unity（カーブを補間する）との差を見直す。
4. Default Profile の時期。Default Profile は FR-VOL-01 に入るが、置き場所（Render Pipeline Asset の Inspector、FR-INS-09）と中身（Exposure と Tonemapping）は後のまとまりで作る。おすすめ: FR-VOL-01 では仕組み（`VolumeManager` に Default Profile を渡すとブレンドの手順 1 で使う）だけを作り、テスト用の Profile で確かめる。欄は FR-INS-09、中身は PP パイプラインの骨格と基本トーンマップ（FR-PP-01）と Exposure（自動・物理カメラ）（FR-PP-03）のときに入れる。
5. Vector2 のパラメータ。D-VOL-07 の例（Vignette の `center`）は 2 要素だが、D-VOL-02 の型に Vector2 が無い。おすすめ: FR-VOL-01 は D-VOL-02 の 8 型だけで作り、Vector2 は Bloom・レンズ系の効果（FR-PP-02）の Vignette を作る前に、決定記録に D- として足してから加える。

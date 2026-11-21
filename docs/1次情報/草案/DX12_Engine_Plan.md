# DX12 フォトリアル・レンダリングエンジン 開発計画書

| 項目 | 内容 |
|---|---|
| バージョン | v0.1（ドラフト） |
| 作成日 | 2026-11-18 |
| 言語 / API | C++20 / DirectX 12（Agility SDK 1.620.x） |
| UI | Dear ImGui 1.93（docking ブランチ）＋ ImGuizmo |
| 手本 | Unity URP（Volume フレームワーク、Renderer Feature、Surface Cache GI） |
| ワイヤーフレーム | [DX12エンジン エディタ ワイヤーフレーム](https://claude.ai/artifact/HLN1nCvjjvT2yUEp4bVsqV) |

---

## 0. この計画書の使い方

- §1〜§2 で「何を・なぜ」、§3〜§9 で設計、§10 でタスク、§11 で検証方法を決める。
- **1 タスク = 1 セッション**。同じファイルに書き込むタスクは 1 つにまとめるか、先行タスクでスタブを用意して書き込み先が重ならないようにしてある（§10.0）。
- タスクの状態は `未着手` / `実装済み・未検証` / `検証済み` の 3 つ。テストを回していないものは「未検証」と書く。
- 許容値（§11.3）を変えるときは、先にこの計画書を書き換えてから実装・テストを直す。

---

## 1. ゴールと非ゴール

### 1.1 ゴール

1. **URP 相当のフォトリアル描画**: PBR（GGX）、影（CSM）、IBL、物理ベースの空、HDR パイプライン、GTAO、SSR。
2. **Volume によるポストプロセスの付け替え**: Unity の Global Volume / Local Volume と同じ操作感。`Volume` / `VolumeProfile` / `VolumeComponent` / `VolumeParameter<T>` / `VolumeManager` を C++ で再現し、ブレンドも同じ式にする。
3. **最新機能のキャッチアップ**:
   - Surface Cache GI（Unity 6.7 の SCGI 相当のリアルタイム間接拡散光）
   - 最新トーンマッピング（ACES 2.0 / Khronos PBR Neutral / AgX）と HDR 出力
   - URP 6.7 で入る SSR / GTAO 相当
4. **Unity 風エディタ**: Dear ImGui で Hierarchy / Inspector / Scene / Game / Project / Console / Lighting / Rendering Debugger を再現する。

### 1.2 当面やらないこと

- モバイル、Vulkan / Metal 対応（DX12 専用）
- アニメーション、物理、オーディオ、ビルド・パッケージング
- C# スクリプティング（§10.9 に将来課題として置き、Reflection の設計だけ合わせておく）
- DXR 非対応 GPU での GI（フォールバックはストレッチ目標）

### 1.3 開発環境の前提

- Windows 11、**DXR Tier 1.1 対応 GPU**（SCGI に必須）
- IDE: Rider（C++）。ビルドには MSVC ツールセットと Windows SDK（Build Tools for Visual Studio）が必要。Visual Studio 本体は不要
- ビルド: `.sln` / `.vcxproj`（MSBuild）。DirectX 系は NuGet、それ以外は git submodule

---

## 2. 2026 年 11 月時点の最新動向（キャッチアップ）

### 2.1 Unity / URP

| 項目 | 内容 | このエンジンでの扱い |
|---|---|---|
| Unity 6.5（2026-06-15） | Built-in RP を非推奨化、HDRP はメンテナンスモードへ。URP は on-tile ポストプロセスでモバイル HDR に対応 | URP を手本にする方針の裏付け |
| **Surface Cache GI**（6.7 でプレビュー、6.7 LTS で正式予定） | URP 向けのリアルタイム間接拡散光。ベイク不要。DX12 では HW レイトレ、それ以外は compute フォールバック。UnifiedRayTracing 上に構築。Frostbite の GIBS、kajiya の irradiance cache、NVIDIA SHARC に着想。画素単位ではなく「パッチ」単位でサンプルを取りレイ数を抑える。拡散のみ | §8 で同等機能を設計 |
| SCGI の設定 | Renderer Feature（設定なし）＋ Volume Override（Add Override > Lighting > Surface Cache Global Illumination）。State / Intensity / 品質プリセット / Size / Distance Fallback / Sample Count / Warm-up Sample Multiplier など。ベイク GI に足すのではなく置き換え、透明には適用しない | 同名のオーバーライドを作る（§8.5） |
| SSR for URP（6.7 目標） | 画面空間レイマーチの光沢反射。SCGI（拡散）と単純加算で併用できる | M5 で実装 |
| GTAO for URP（6.7 目標） | SSAO を GTAO 方式へ刷新。SSAO オーバーライドの Mode で GTAO を選ぶ | M5 で実装 |
| URP の PP オーバーライド（6.7） | Bloom / Channel Mixer / Chromatic Aberration / Color Adjustments / Color Curves / Color Lookup / Depth of Field / Film Grain / Lens Distortion / Lift Gamma Gain / Motion Blur / Panini Projection / Screen Space Lens Flare / Shadows Midtones Highlights / Split Toning / Tonemapping / Vignette / White Balance の 18 種 | §7 で全部を優先度付きで実装 |
| 6.7 beta | URP Upscaler Priority List が追加 | M7 のアップスケーラ選択 UI の参考 |

### 2.2 DirectX 12

| 項目 | 内容 | 採用 |
|---|---|---|
| Agility SDK **1.620.2**（retail、2026-11-09） | Batched Async Commands、Fence Barriers Tier 1、GPU 診断（DX Dump Files など）、Advanced Shader Delivery の改善 | **採用**（`D3D12SDKVersion = 620`） |
| Agility SDK 1.619.x（retail） | Shader Model 6.9（SER、Opacity Micromaps、Long Vector） | SM 6.9 は任意機能として後から試す |
| 1.720 / 1.722 preview | SM 6.10 の機能（linalg::Matrix など）、クラスタ化ジオメトリ向け DXR、分割 TLAS | 追わない |

- **ベースライン**: Shader Model 6.6（`ResourceDescriptorHeap` による bindless）＋ DXR 1.1（インライン `RayQuery`）。
- SER（SM 6.9）は SCGI のトレース高速化で試す（M7）。

### 2.3 UI・色管理・GI の研究

- **Dear ImGui 1.93.0**（2026-10-14）。docking ブランチにもタグがある。docking ブランチを使う。
- **ACES 2.0**: 出力変換を全面的に作り直し。中間調のコントラストが弱まり、ハイライトのロールオフが緩やかになった。OCIO 2.4.2 で対応が完了し、OCIO 2.5 で ACES 2.0 版の組み込み config が入った → OCIO で 3D LUT にベイクして使うのが一番手軽。
- **Khronos PBR Neutral**（2024-05）: ベースカラーを忠実に出すことを狙ったトーンマッパ。サンプル実装は GLSL で十数行、逆変換も解析的に書ける。
- **Lumen の Surface Cache**: メッシュに貼った「カード」に材質と照明をキャッシュし、SDF / HW レイのヒット点でそこから補間する。材質の評価をレイ間で共有できるのが利点。
- **参考実装**: NVIDIA SHARC（ワールド空間ハッシュの放射輝度キャッシュ。シェーダのみ配布）、EA GIBS（画面に入った面をサーフェルで離散化）、kajiya（Rust + Vulkan。クリップマップの irradiance cache。2026-06-01 にアーカイブ済み。Rust のコードリーディング教材にもなる）。

---

## 3. 全体アーキテクチャ

### 3.1 レイヤ構成

```text
+-------------------------- Editor (Dear ImGui docking) --------------------------+
| Hierarchy | Inspector (PropertyDrawer) | Scene/Game View | Project | Console     |
| Lighting  | Rendering Debugger | Undo/Redo | Selection | Gizmo (ImGuizmo)         |
+-------------------+---------------------------------------------------------------+
                    | reflection / commands
+-------------------v-----------+     +------------------------------------------+
| Scene (EnTT ECS)              |     | Volume Framework                          |
| Transform / MeshRenderer /    |<--->| Volume, VolumeProfile, VolumeComponent,   |
| Light / Camera / Volume ...   |     | VolumeParameter<T>, VolumeManager -> Stack|
+-------------------+-----------+     +---------------------+--------------------+
                    | extract (RenderScene snapshot)         |
+-------------------v----------------------------------------v--------------------+
| Renderer (URP-like: RenderPipelineAsset + Renderer + RenderFeatures)             |
| Depth -> GBuffer -> Shadows -> GTAO -> SurfaceCacheGI -> Lighting -> Sky ->      |
| Transparent(Forward+) -> SSR -> TAA -> PostProcess -> Editor overlays -> ImGui   |
+-------------------+----------------------------------------+--------------------+
                    |                                        |
+-------------------v-----------------+   +------------------v--------------------+
| RenderGraph                          |   | Asset (GUID/.meta, glTF, DDS/PNG,    |
| auto barriers, transient, GPU timer  |   | Shader(DXC), Profile/Scene JSON)     |
+-------------------+-----------------+   +---------------------------------------+
                    |
+-------------------v------------------------------------------------------------+
| RHI (D3D12): Device, Queues, Bindless heap, D3D12MA, Upload ring, PSO cache,    |
| DXR (BLAS/TLAS), Timestamp queries, Debug Layer / GPU-Based Validation          |
+-------------------+------------------------------------------------------------+
                    |
              Platform (Win32 window / input / file watcher)
```

### 3.2 Unity との対応表

| Unity | 本エンジン | メモ |
|---|---|---|
| GameObject / Transform | Entity + `Transform`（EnTT） | 親子は Relationship コンポーネント |
| MonoBehaviour（データ部分） | ECS コンポーネント struct ＋ Reflection 登録 | 将来 C# から定義できるようにする |
| Scene（.unity） | `.scene`（JSON） | アセットは GUID 参照 |
| URP Asset / Universal Renderer Data | `RenderPipelineAsset` / `RendererData`（JSON） | Renderer Features のリストを持つ |
| ScriptableRendererFeature / ScriptableRenderPass | `RenderFeature` / RenderGraph のパス | |
| RenderGraph（Unity 6） | `RenderGraph` | 依存から実行順とバリアを決める |
| Volume / VolumeProfile / VolumeComponent / VolumeParameter&lt;T&gt; / VolumeManager / VolumeStack | **同名で実装** | §6 |
| CustomEditor / PropertyDrawer | Inspector ＋ PropertyDrawer レジストリ | 型 → 描画関数 |
| Undo.RecordObject | `UndoStack` ＋ `Command` | |
| Lighting ウィンドウ / Rendering Debugger | 同名パネル | SCGI のデバッグもここ |
| Frame Debugger | Render Graph Viewer ＋ PIX | |

### 3.3 フレームの流れ

1. メインスレッド: 入力 → エディタ UI（ImGui）→ シーン更新 → `VolumeManager::Update(stack, cameraPos)` → 描画データ抽出（RenderScene スナップショット）
2. 描画: RenderGraph 構築 → コンパイル（カリング・バリア解決）→ 実行
3. フレーム・イン・フライトは 2〜3。定数とアップロードはフレームごとのリングバッファ
4. 当面はシングルスレッドで記録。パス単位の並列記録は M7 以降

### 3.4 ディレクトリ構成案

```text
Engine/
  Source/
    Core/          ログ, アサート, 数学(DirectXMath ラッパ), ハンドル, GUID
    Platform/      Win32 ウィンドウ, 入力, ファイル監視
    RHI/           Device, Queue, CommandList, Descriptor(bindless), Resource, Upload,
                   Shader(DXC), PSOCache, Swapchain, Raytracing, Timestamp
    RenderGraph/
    Renderer/
      Passes/      GBuffer, DeferredLighting, Shadows, LightCulling, Sky, Transparent, GTAO, SSR ...
      PostProcess/ PostProcessPass, LutBuilder, Bloom, Exposure, TAA, DepthOfField ...
      GI/          SurfaceCache
      Debug/
    Volume/        VolumeParameter, VolumeComponent, VolumeProfile, VolumeManager, VolumeStack
      Overrides/   Tonemapping.h, Bloom.h, Vignette.h, SurfaceCacheGI.h ...（1 オーバーライド 1 ファイル）
    Scene/         Components/, Scene, Hierarchy, Serialization
    Asset/         AssetDatabase, Importers(glTF, Texture), Meta
    Reflection/    TypeRegistry, マクロ
    Editor/        EditorApp, Style, Undo/, Panels/, PropertyDrawers/, Widgets/, Gizmos/
  Shaders/         Common/, Lit/, Lighting/, PostProcess/, GI/, RT/, Editor/
  Tests/           Unit/（doctest）, Images/（golden）, Scenes/
  Tools/           ImageDiff/
  External/        imgui(docking), ImGuizmo, D3D12MA, EnTT, cgltf, meshoptimizer, json, doctest
  Assets/          テスト用シーンとモデル（Cornell Box, Sponza など）
```

### 3.5 規約

| 項目 | 決定 | 理由 |
|---|---|---|
| 座標系 | 左手系・Y-up・メートル | Unity と同じ。glTF（右手系）は読み込み時に Z を反転し、巻き順も反転 |
| 深度 | Reverse-Z（`D32_FLOAT`、near=1 / far=0） | 遠景の精度 |
| 色 | シーンはリニア HDR、出力は sRGB（SDR）か HDR10 / scRGB | |
| 光の単位 | 物理単位（Directional = lux、Point/Spot = lm / cd）＋ 露出（EV100）＋ プリエクスポージャ | フォトリアル寄り（HDRP の考え方） |
| Smoothness | Unity と同じく Smoothness（= 1 − Roughness）で持つ | Unity のアセットと感覚を合わせる |
| シェーダ | HLSL、DXC、SM 6.6 ベース。グローバル bindless のルートシグネチャ 1 種＋ルート定数 | |
| 拡張の追加方法 | パネル / PropertyDrawer / VolumeComponent / RenderFeature は**自己登録マクロ**で追加 | 既存ファイルを触らずに機能を足せる（§10.0） |

---

## 4. 技術スタック

| 用途 | 採用 | 導入 | 備考 |
|---|---|---|---|
| D3D12 ランタイム | Agility SDK 1.620.x | NuGet `Microsoft.Direct3D.D3D12` | `D3D12SDKVersion=620` と `D3D12SDKPath=".\\D3D12\\"` を export |
| シェーダコンパイラ | DXC | NuGet `Microsoft.Direct3D.DXC` | ライブラリとして組み込み、ホットリロード |
| GPU マーカー | WinPixEventRuntime | NuGet | PIX で計測 |
| メモリ確保 | D3D12 Memory Allocator | submodule | |
| テクスチャ | DirectXTex | NuGet（`directxtex_desktop_win10`） | DDS / BC 圧縮 / PNG |
| メッシュ | cgltf ＋ meshoptimizer | submodule | |
| UI | Dear ImGui 1.93（docking）＋ ImGuizmo | submodule | Win32 / DX12 バックエンド |
| ECS | EnTT | submodule | `Scene` / `Entity` の薄いラッパ越しに使い、自作 ECS に差し替えてもエディタ側は変えない |
| シリアライズ | nlohmann/json | submodule | Scene / Profile / .meta |
| テスト | doctest | submodule | CPU テスト。画像テストは自作 CLI |
| 画像比較 | 自作（MAE / 最大誤差）＋ 任意で NVIDIA FLIP | submodule | GI の誤差評価 |
| 色変換 | OpenColorIO（ツールとしてのみ） | 外部 | ACES 2.0 の LUT ベイク用。エンジンには組み込まない |
| 計測 | PIX、任意で Tracy | | |

---

## 5. レンダリングパイプライン設計

### 5.1 パス構成

| # | パス | 主な入力 | 主な出力 | URP での相当 / 備考 |
|---|---|---|---|---|
| 1 | Depth Prepass | メッシュ | Depth | Depth Priming |
| 2 | GBuffer | メッシュ / マテリアル | GBuffer0〜3、Motion Vectors | Deferred（MV もここで出す） |
| 3 | Shadow Maps | ライト | CSM 配列、シャドウアトラス | Main / Additional Light Shadows |
| 4 | Depth Pyramid（Hi-Z） | Depth | HZB | SSR / GTAO 用 |
| 5 | GTAO | Depth、Normal | AO（半解像度） | SSAO（GTAO モード） |
| 6 | **Surface Cache GI** | GBuffer、TLAS | 間接拡散光 | SCGI |
| 7 | Clustered Light Culling | ライト | クラスタごとのライトリスト | Forward+ |
| 8 | Deferred Lighting | GBuffer、影、AO、GI、IBL | Scene Color（HDR） | Deferred Lighting |
| 9 | Sky / Atmosphere | 大気 LUT | Scene Color | Skybox |
| 10 | SSR | 前フレームの色（再投影）、HZB | 鏡面の間接光 | SSR（6.7） |
| 11 | Transparent | クラスタリスト | Scene Color | Forward+ の透明 |
| 12 | TAA / Upscale | Color、MV、History | Color | TAA / STP |
| 13 | Post Process | Color、VolumeStack | 出力 | Post-processing（§6.6） |
| 14 | Editor Overlay | | グリッド、ギズモ、選択アウトライン | |
| 15 | ImGui | | Back Buffer | |

### 5.2 GBuffer（URP の Deferred に揃える）

| RT | フォーマット | RGB | A |
|---|---|---|---|
| GBuffer0 | `R8G8B8A8_SRGB` | Albedo | Material Flags |
| GBuffer1 | `R8G8B8A8_UNORM` | Metallic（R）/ Specular | Occlusion |
| GBuffer2 | `R8G8B8A8_UNORM` | Normal（八面体エンコードを 24bit に詰める） | Smoothness |
| GBuffer3 | `R16G16B16A16_FLOAT` | Emission ＋ ライティングの蓄積 | — |
| Motion Vectors | `R16G16_FLOAT` | 画面空間速度 | — |
| Depth | `D32_FLOAT`（Reverse-Z） | — | — |

### 5.3 マテリアルと BRDF

- **Lit（Metallic ワークフロー）**: Base Color / Metallic / Smoothness / Normal / Occlusion / Emission
- 拡散: Lambert（あとで Burley）
- 鏡面: GGX ＋ Height-correlated Smith ＋ Schlick Fresnel ＋ **マルチスキャッタリング補償**（粗い金属が暗くならない）
- IBL: Split-sum（プリフィルタ済み鏡面キューブ ＋ DFG LUT）、拡散は SH9、Specular Occlusion
- 透明: Forward+、Premultiplied Alpha

### 5.4 ライトと影

- Directional: CSM 4 分割、テクセルスナップで安定化、PCF 5×5（PCSS は任意）
- Point / Spot: シャドウアトラス、クラスタードカリング（16×9×24）
- Contact Shadows（画面空間）は任意項目

### 5.5 空と環境光

- Hillaire 2020 の大気散乱（Transmittance / Multi-scattering / Sky-View の各 LUT）
- 空から環境キューブを再生成（太陽が動いたときだけ）→ 鏡面プリフィルタと SH9 を作る。SH9 は SCGI の Distance Fallback にも使う
- Reflection Probe（Box Projection）

### 5.6 RenderGraph

- `AddPass(name, setup, execute)`。setup で `Read / Write / Create` を宣言する（Unity 6 の RenderGraph と同じ考え方）
- 依存関係から実行順とリソースバリアを自動で決める（まず従来の `ResourceBarrier`、のちに Enhanced Barriers）
- 使われないパスはカリング、トランジェントリソースは Placed Resource でエイリアス
- 全パスに PIX マーカーとタイムスタンプ → Rendering Debugger でパスごとの GPU 時間を表示

---

## 6. Volume フレームワーク（Global Volume の再現）

### 6.1 Unity の仕組み（設計の前提）

- **Volume**（シーン上のコンポーネント）: Mode（Global / Local）、Blend Distance（Local のみ）、Weight、Priority、Profile
- **VolumeProfile**（アセット）: VolumeComponent（＝オーバーライド）のリスト。複数シーンで共有できる
- **VolumeComponent**: `active` と VolumeParameter の集まり。各パラメータは `overrideState`（Inspector 左のチェック）を持つ
- **VolumeManager**: カメラ位置とレイヤーで Volume を集め、Priority の低い順にブレンドして **VolumeStack**（カメラごとの最終値）を作る。チェックが入ったパラメータだけが上書きされる
- 各エフェクトは描画時に VolumeStack から自分のコンポーネントを取り出して使う

### 6.2 クラス設計（C++）

```cpp
// ※ 設計スケッチ（擬似コード）。実装では各 Parameter に (既定値, 範囲) を受け取るコンストラクタを持たせる

// ---------- Parameter ----------
struct VolumeParameterBase {
    bool overrideState = false;
    virtual ~VolumeParameterBase() = default;
    virtual void CopyValueFrom(const VolumeParameterBase& src) = 0;          // 既定値へのリセット等
    virtual void Interp(const VolumeParameterBase& from,
                        const VolumeParameterBase& to, float t) = 0;          // ブレンド
    virtual void Serialize(Json& j) const = 0;
    virtual void Deserialize(const Json& j) = 0;
    virtual TypeId ValueType() const = 0;                                     // PropertyDrawer の選択に使う
};

template<class T>
struct VolumeParameter : VolumeParameterBase {
    T value{};
    // 既定: t > 0 なら to を採用（bool / enum / texture）。float や Color は特殊化で lerp
    void Interp(const VolumeParameterBase& from, const VolumeParameterBase& to, float t) override;
};

struct FloatParameter        : VolumeParameter<float> {};                 // lerp
struct ClampedFloatParameter : FloatParameter { float min, max; };          // Slider
struct MinFloatParameter     : FloatParameter { float min; };               // Drag（下限あり）
struct ColorParameter        : VolumeParameter<Float4> { bool hdr, showAlpha; };
using  BoolParameter         = VolumeParameter<bool>;
template<class E> using EnumParameter = VolumeParameter<E>;                // 補間しない
using  TextureParameter      = VolumeParameter<AssetRef<Texture>>;
using  CurveParameter        = VolumeParameter<Curve>;                      // Color Curves 用

// ---------- Component（= オーバーライド） ----------
class VolumeComponent {
public:
    bool active = true;
    virtual ~VolumeComponent() = default;
    virtual std::span<VolumeParameterBase* const> Parameters() = 0;
    virtual const char* MenuPath() const = 0;       // "Post-processing/Bloom"（Add Override のメニュー）
    virtual bool IsActive() const { return active; } // 効果がゼロならパスごとスキップ
};

// 宣言例。自己登録マクロで VolumeManager に型が登録される
class Bloom final : public VolumeComponent {
    VOLUME_COMPONENT(Bloom, "Post-processing/Bloom");
public:
    MinFloatParameter     threshold     { 0.9f, /*min*/0.0f };
    MinFloatParameter     intensity     { 0.0f, 0.0f };
    ClampedFloatParameter scatter       { 0.7f, 0.0f, 1.0f };
    ColorParameter        tint          { Color::White, /*hdr*/false, /*alpha*/false };
    MinFloatParameter     clamp         { 65472.0f, 0.0f };
    BoolParameter         highQualityFiltering { false };
    TextureParameter      dirtTexture;
    MinFloatParameter     dirtIntensity { 0.0f, 0.0f };
    VOLUME_PARAMS(threshold, intensity, scatter, tint, clamp, highQualityFiltering,
                  dirtTexture, dirtIntensity);
    bool IsActive() const override { return active && intensity.value > 0.0f; }
};
```

Unity（C#）で書くとこうなるもの、と 1:1 で対応させる:

```csharp
[VolumeComponentMenu("Post-processing/Bloom")]
public sealed class Bloom : VolumeComponent, IPostProcessComponent {
    public MinFloatParameter threshold = new MinFloatParameter(0.9f, 0f);
    public MinFloatParameter intensity = new MinFloatParameter(0f, 0f);
    // ...
    public bool IsActive() => intensity.value > 0f;
}
```

```cpp
// ---------- Profile / Volume / Manager ----------
struct VolumeProfile {                       // アセット（.volumeprofile）
    std::vector<std::unique_ptr<VolumeComponent>> components;
    template<class T> T* Add();
    template<class T> T* TryGet();
    void Remove(TypeId type);
};

struct Volume {                              // ECS コンポーネント
    bool   isGlobal      = true;
    float  blendDistance = 0.0f;             // Local のみ
    float  weight        = 1.0f;             // 0..1
    float  priority      = 0.0f;
    AssetRef<VolumeProfile> profile;
    VolumeShape shape;                       // Local 用（Box / Sphere）。本家は Collider を使う
};

class VolumeManager {
public:
    VolumeStack CreateStack();               // 登録済み全型の「既定値」インスタンスを持つ
    void Update(VolumeStack& stack, const Float3& triggerPos, LayerMask mask);
    void SetDefaultProfile(AssetRef<VolumeProfile>);  // Unity 6 の Default Volume Profile 相当
};
```

### 6.3 ブレンド（`VolumeManager::Update`）

Unity と同じ式にして、Unity で作った設定値の感覚をそのまま使えるようにする。

```text
1. stack の全パラメータを既定値に戻す（Default Profile があればそれを上書き）
2. 対象 Volume を priority 昇順にソート（後に適用されたものが勝つ）
3. for volume in volumes:
     if !enabled || profile == null || weight <= 0: continue
     if Global:
         t = weight
     else:
         d2 = (形状までの最短距離)^2   // 内側なら 0
         b2 = blendDistance^2
         if d2 > b2: continue
         t = weight * (b2 > 0 ? 1 - d2 / b2 : 1)     // 二乗距離の比で減衰（本家と同じ）
     for comp in profile.components where comp.active:
         s = stack.Get(comp.type)
         for (sp, vp) in zip(s.params, comp.params) where vp.overrideState:
             sp.Interp(sp, vp, t)    // float / Color は lerp、bool / enum は t > 0 で置換
4. PostProcess / GI / Sky の各パスは stack から値を読む
```

### 6.4 Inspector の描画仕様

ワイヤーフレームの画面 02 に対応。

```text
+------------------------------------------------------------+
| [x] Global Volume                               [ ] Static |
| Tag [Untagged v]          Layer [Default v]                |
+------------------------------------------------------------+
| > Transform                                    (?) (=) (:) |
| v [x] Volume                                   (?) (=) (:) |
|   Mode          [Global                    v]              |
|   Weight        [=================o--]  1                  |
|   Priority      [0                       ]                 |
|   Profile       [Post-processing Profile (o)] [New][Clone] |
|  +-------------------------------------------------------+ |
|  | v [x] Vignette                              (?)  (:)  | |
|  |   ALL  NONE                                           | |
|  |   [ ] Color       [#000000 (disabled)        ]        | |
|  |   [ ] Center      X [0.5]  Y [0.5]                    | |
|  |   [x] Intensity   [===o-----------------] 0.1         | |
|  |   [x] Smoothness  [=====o---------------] 0.25        | |
|  |   [ ] Rounded     [ ]                                 | |
|  | > [x] Tonemapping                           (?)  (:)  | |
|  |                 [      Add Override      ]            | |
|  +-------------------------------------------------------+ |
|                 [      Add Component      ]                |
+------------------------------------------------------------+
```

- 各オーバーライドは折りたたみヘッダ。左に `active` チェック、右に「?」（ヘルプ）と「⋮」（Reset / Remove / Copy Settings / Paste Settings / Show Additional Properties）
- 本体の先頭に `ALL` / `NONE`（overrideState の一括 ON/OFF）
- 各行は「override チェック ｜ ラベル ｜ 値」。チェックが外れている行はラベルを灰色にし、値ウィジェットを `BeginDisabled()` で無効化
- `Add Override` は検索付きポップアップ。カテゴリは `Post-processing` / `Lighting` / `Sky` / `Exposure`。追加済みの型は灰色
- 編集はすべて Undo 対象。Profile は共有アセットなので、変更はアセットに保存される（Unity と同じく、同じ Profile を使う別シーンにも反映）
- Local Volume は Scene View に形状とブレンド距離のギズモを出す

### 6.5 Profile のファイル形式（例）

```json
{
  "type": "VolumeProfile",
  "guid": "6f1c2a9e-...",
  "components": [
    { "type": "Tonemapping", "active": true,
      "params": { "mode": { "override": true, "value": "ACES2" } } },
    { "type": "Vignette", "active": true,
      "params": {
        "color":      { "override": false, "value": [0, 0, 0, 1] },
        "center":     { "override": false, "value": [0.5, 0.5] },
        "intensity":  { "override": true,  "value": 0.1 },
        "smoothness": { "override": true,  "value": 0.25 },
        "rounded":    { "override": false, "value": false } } }
  ]
}
```

### 6.6 ポストプロセスの実行順（URP に準拠）

```text
[Exposure(自動露出の計測)] -> TAA/Upscale -> Depth of Field -> Motion Blur -> Panini Projection
 -> Bloom -> Screen Space Lens Flare
 -> Uber pass:  Lens Distortion -> Chromatic Aberration -> Bloom 合成(+Dirt) -> Vignette
                -> Color Grading LUT の適用（トーンマップ込み）
 -> Final pass: Film Grain -> Dither -> (FXAA) -> 出力エンコード(sRGB / PQ / scRGB)
```

- **Color Grading LUT ビルダー**: White Balance / Color Adjustments / Channel Mixer / Lift Gamma Gain / Shadows Midtones Highlights / Split Toning / Color Curves / Color Lookup / Tonemapping を、LogC 空間の 32³ 3D LUT にコンピュートで焼く。VolumeStack のハッシュが変わったフレームだけ作り直す
- このため ACES 2.0 のような重い表示変換でも、毎フレームのコストは LUT 参照 1 回で変わらない
- **Exposure** は HDRP のオーバーライド相当（URP には無い拡張）。プリエクスポージャとしてライティングにも反映する

---

## 7. ポストプロセス機能一覧と優先度

パラメータ名は Unity と同じにする（Unity で作った値を移しやすくするため）。

| エフェクト | 主なパラメータ | 優先度 | タスク |
|---|---|---|---|
| Tonemapping | Mode（None / Neutral / ACES / **ACES 2.0** / **AgX** / **PBR Neutral**）、HDR 出力時の Paper White / Min・Max Nits | P0（新モードは P1） | M4-03、M5-05 |
| Color Adjustments | Post Exposure, Contrast, Color Filter, Hue Shift, Saturation | P0 | M4-03 |
| White Balance | Temperature, Tint | P0 | M4-03 |
| Bloom | Threshold, Intensity, Scatter, Tint, Clamp, High Quality Filtering, Dirt Texture / Intensity | P0 | M4-04 |
| Vignette | Color, Center, Intensity, Smoothness, Rounded | P0 | M4-04 |
| Chromatic Aberration | Intensity | P0 | M4-04 |
| Lens Distortion | Intensity, X / Y Multiplier, Center, Scale | P0 | M4-04 |
| Film Grain | Type, Intensity, Response | P0 | M4-04 |
| Exposure（拡張） | Mode（Fixed / Automatic Histogram / Physical Camera）、Fixed EV100、Compensation、Limit Min / Max、Adaptation Speed、Histogram Percentages | P0 | M4-05 |
| Channel Mixer | Red / Green / Blue 出力ごとの係数 | P1 | M4-06 |
| Lift Gamma Gain | Lift, Gamma, Gain | P1 | M4-06 |
| Shadows Midtones Highlights | 各色 ＋ 範囲 | P1 | M4-06 |
| Split Toning | Shadows, Highlights, Balance | P1 | M4-06 |
| Color Curves | Master / Red / Green / Blue / Hue vs Hue / Hue vs Sat / Sat vs Sat / Lum vs Sat | P1 | M4-06（カーブエディタ自作） |
| Color Lookup | Lookup Texture, Contribution | P1 | M4-06 |
| Depth of Field | Mode（Gaussian / Bokeh）、Focus Distance、Focal Length、Aperture、Blade Count ほか | P1 | M5-02 |
| Motion Blur | Mode（Camera Only / Camera and Objects）、Quality、Intensity、Clamp | P1 | M5-02 |
| Panini Projection | Distance, Crop to Fit | P1 | M5-02 |
| Screen Space Lens Flare | Intensity、Tint、Bloom Mip、各フレアの倍率、Streaks | P1 | M5-03 |
| HDR 出力 | HDR10（PQ）/ scRGB、Paper White、Max Nits | P1 | M5-05 |
| Upscaler | 自前 TAAU → FSR / DLSS / XeSS を優先順位リストで選択 | P2 | M7-02 |

Volume で切り替える「ポストプロセス以外」のオーバーライド:

| オーバーライド | カテゴリ | タスク |
|---|---|---|
| Screen Space Ambient Occlusion（Mode = GTAO） | Lighting | M5-04 |
| Screen Space Reflection | Lighting | M5-04 |
| **Surface Cache Global Illumination** | Lighting | M6-03〜05 |
| Physically Based Sky（太陽・大気パラメータ） | Sky | M3-04 |

---

## 8. Surface Cache GI 設計

### 8.1 Unity SCGI の要点（調査結果）

- URP 向けのリアルタイム間接**拡散**光。ベイクも事前計算も不要（鏡面は Reflection Probe や SSR と組み合わせる）
- DX12 では HW レイトレ、他の API では遅い compute フォールバック
- 画素単位ではなく**パッチ単位**でパストレースのサンプルを取り、レイ数を抑える
- カバー範囲は Volume の **Size** で指定（シャドウマップの距離設定に近い感覚）。デバッグ表示に **Cell Index** がある
- **Temporal Smoothing** で「遅延 ↔ ノイズ」を調整。0 に近いほど遅延は減るがノイズが増え、Sample Count を上げて補う
- ベイク GI に足すのではなく置き換える。透明物には適用しない
- 着想元: Frostbite の GIBS、kajiya の irradiance cache、NVIDIA SHARC（どれかをそのまま実装したものではない）

### 8.2 方式の比較と選定

| 方式 | キャッシュの単位 | トレース | 長所 | 短所 | 判定 |
|---|---|---|---|---|---|
| Lumen Surface Cache | メッシュごとの「カード」をアトラスに格納 | SDF / HW RT | 高品質、反射にも使える | カード生成・SDF 生成・アトラス管理が重い | ストレッチ |
| GIBS | 画面に入った面にサーフェルを動的配置 | HW RT | 事前計算不要、規模に強い | サーフェルの生成・削除と加速構造が複雑 | 参考 |
| SHARC | ワールド空間のボクセルをハッシュ管理 | HW RT | 実装が小さい、メモリ固定 | ボクセル境界のブロック感 | 参考（データ構造） |
| kajiya | クリップマップ、参照された所だけ割り当て | HW RT | 自分自身を参照して無限バウンス | 実装が大きい | 参考（更新戦略） |
| **本エンジン** | **カメラ追従クリップマップ上の「パッチ」＝（セル × 法線方向）をハッシュで管理** | **DXR 1.1 `RayQuery`（compute）** | 実装量が中程度。Unity SCGI と同じ操作感（Size / Sample Count / Temporal Smoothing） | ブロック感は補間とデノイズで抑える | **採用** |

### 8.3 データ構造（GPU）

```hlsl
// パッチのキー = クリップマップ段 + セル座標 + 法線方向（八面体で 8 方向に量子化）
//   法線方向をキーに含めるので、薄い壁の表と裏は別パッチになり光漏れしにくい
uint64_t MakePatchKey(uint level, int3 cell, uint normalBucket);

struct PatchEntry {          // 40 bytes
    float3 irradiance;       // 法線側半球の放射照度 E（RGB）
    float  sampleCount;      // 蓄積サンプル数（EMA の重みに使う）
    float3 position;         // 代表位置（レイの始点）
    uint   packedNormal;     // oct16x2
    uint   lastSeenFrame;    // エビクション用
    uint   flags;            // 新規 / 有効 / 要トレース
};
// HashKeys : RWStructuredBuffer<uint64_t>   オープンアドレス法、InterlockedCompareExchange で挿入
// Patches  : RWStructuredBuffer<PatchEntry> 容量 2^18（既定、約 10MB）〜 2^20
// 64bit アトミックが使えない GPU では 32bit キー 2 本で代替する
```

- クリップマップ例: Size = 64m、4 段、セルサイズ 0.25 / 0.5 / 1 / 2m。カメラからの距離で段を選ぶ
- キーとハッシュ関数は `.hlsli` と C++ の両方でコンパイルできる共通ヘッダに置き、CPU テストできるようにする

### 8.4 フレームごとの処理

```text
[A] Allocate（CS、1/4 解像度、毎フレームずらす）
    GBuffer から位置と法線 → キー → ハッシュ検索 / 挿入 → lastSeenFrame 更新
    新規パッチは「要トレース」に印を付ける
[B] Schedule（CS）
    今フレームの更新対象を選ぶ（新規を優先 + 残りはラウンドロビン、予算内）
    新規パッチには Warm-up Sample Multiplier を掛ける → Indirect Dispatch の引数を作る
[C] Trace（CS + RayQuery）
    パッチごとに Sample Count 本のコサイン重み付きレイ
      ヒット: bindless で材質取得 → 直接光（太陽はシャドウレイ、局所光は確率的に 1〜2 灯）
              + ヒット点のパッチを参照（= フレームを跨いだ無限バウンス）
              + 参照先が無い / 範囲外なら Distance Fallback（環境 SH9）
      ミス:   空（SH9 / 環境キューブ）
    推定: E ≈ π × (Σ L_i) / N                      （コサイン重み付きサンプリング）
    蓄積: E ← lerp(E, E_new, α),  α = max(1/(n+1), 1 − TemporalSmoothing)
[D] Evict（CS、数フレームに 1 回）
    lastSeenFrame が古いパッチを解放（トゥームストーン → 定期的にコンパクション）
[E] Resolve（CS、半解像度）
    画素ごとに周囲 2×2×2 セルのパッチを、距離・法線の一致度・有効性で重み付き補間
    → エッジ保存の空間フィルタ（À-Trous 2〜3 回）→ モーションベクトルで時間累積
    → 深度と法線を見て全解像度へアップサンプル
[F] Lighting で合成
    indirectDiffuse = (albedo / π) × E × (1 − metallic) × AO × Intensity
```

### 8.5 Volume Override（Unity と同じ項目名）

| パラメータ | 型 | 説明 |
|---|---|---|
| State | Enum（Enabled / Disabled） | ON / OFF |
| Intensity | MinFloat | 間接光の倍率。0 でも計算と蓄積は続ける |
| Quality | Enum（Low / Medium / High / Custom） | セルサイズ・サンプル数・容量のプリセット。High で Distance Fallback を有効化 |
| Size | MinFloat（m） | カバー範囲。この外にはパッチを作らない |
| Distance Fallback | Bool | 範囲外を環境から作った SH プローブで照らす |
| Sample Count | ClampedInt | パッチあたり・1 フレームあたりのサンプル数 |
| Warm-up Sample Multiplier | MinFloat | 新しく見えた面のサンプル倍率 |
| Temporal Smoothing | ClampedFloat（0〜1） | 大きいほど安定、遅延も大きい |
| Patch Budget（拡張） | Int | 1 フレームで更新するパッチ数の上限 |
| Debug View（拡張） | Enum | Off / Cell Index / Irradiance / Sample Count / Patch Age |

- Renderer Feature（`SurfaceCacheGIFeature`）は ON/OFF だけで設定を持たず、設定はすべてこのオーバーライドで行う（Unity と同じ）

### 8.6 デバッグビュー

- **GI Only**（生の放射照度）、**Cell Index**（セルごとのランダム色）、**Sample Count**（収束のヒートマップ）、**Patch Age**
- **Hash Occupancy**（使用率のグラフ。容量不足の検知）
- **Ray 可視化**（クリックした画素のパッチから出たレイを線で描く）

### 8.7 検証の考え方

- 先に**リファレンス・パストレーサ**（M6-02）を作り、Cornell Box と Sponza の正解画像（間接拡散成分のみ）を用意する
- CPU 読み戻しテスト: Cornell Box で「赤い壁の近くの床パッチは R/G が大きい」ことを数値で確認（目視不要）
- 許容値は §11.3

### 8.8 段階的な拡張

1. **v1（M6-03）**: キャッシュ本体（割り当て・スケジュール・トレース・エビクション）。結果は CPU 読み戻しで検証
2. **v2（M6-04）**: 画面への Resolve（補間・デノイズ・時間累積・アップサンプル）とライティングへの合成
3. **v3（M7-03）**: SER（SM 6.9）でトレースを並べ替えて高速化、Async Compute
4. **ストレッチ（M6-06）**: DXR 非対応 GPU 向けの compute フォールバック（ボクセル / SDF）、Lumen 風カード方式の試作

---

## 9. エディタ（Dear ImGui）設計

### 9.1 既定レイアウト

ワイヤーフレームの画面 01 に対応。`DockBuilder` で初回起動時にこの配置を作り、以降は `imgui.ini` に保存する。

```text
+--------------------------------------------------------------------------------------+
| File  Edit  Assets  GameObject  Component  Window  Help                              |
| [Hand][Move][Rotate][Scale] [Pivot|Global]   [ > ][ || ][ >| ]   [Layers v][Layout v]|
+------------------+----------------------------------------------+--------------------+
| Hierarchy        | [Scene] [Game]                               | Inspector          |
| [+v] (search)    | Shaded v | Debug: Lit v | Gizmos v | Stats   | [x] Global Volume  |
| v SampleScene *  | +------------------------------------------+ | Tag v    Layer v   |
|    Main Camera   | |                                    [Y]   | | > Transform        |
|    Dir. Light    | |                                 [X]-+-[Z]| | v [x] Volume       |
|  v Environment   | |         (scene render target)            | |   Mode   Global v  |
|      Floor       | |                                          | |   Weight ====o 1   |
|      Walls       | |               [move gizmo]               | |   Profile (o) [New]|
|    Global Volume | |                                          | |  v [x] Vignette    |
|                  | +------------------------------------------+ |    ALL  NONE       |
+------------------+----------------------------------------------+                    |
| [Project] [Console]                                             |    [x] Intensity   |
| Assets > Scenes                                         (search)|  [ Add Override ]  |
| [scene] [profile] [material] [texture] [mesh]                   | [ Add Component ]  |
+-----------------------------------------------------------------+--------------------+
```

### 9.2 パネル一覧

| パネル | 主な機能 | 実装メモ |
|---|---|---|
| Hierarchy | ツリー表示、選択（Ctrl / Shift で複数）、D&D で親子変更、F2 でリネーム、右クリックで作成メニュー、検索、シーン名と未保存マーク | `TreeNodeEx(SpanAvailWidth \| OpenOnArrow)`、`BeginDragDropSource("ENTITY")` |
| Inspector | ヘッダ（Active / 名前 / Static / Tag / Layer）、コンポーネントごとの折りたたみヘッダ（有効チェック・?・⋮）、2 列のプロパティ、Add Component（検索付き） | `BeginTable` 2 列（ラベル列は幅 40% 固定）、PropertyDrawer / CustomEditor レジストリ |
| Scene | フライカメラ（右ドラッグ + WASD）、ImGuizmo、ビューキューブ、グリッド、ID バッファでのピッキング、選択アウトライン、Shading / Debug View の切替、Stats | RT の SRV を `ImGui::Image` で表示 |
| Game | メインカメラの出力、解像度 / アスペクト、Stats | |
| Project | フォルダツリー＋アイコングリッド、パンくず、検索、D&D でシーンへ配置 | |
| Console | ログ一覧、Info / Warning / Error のフィルタと件数、Collapse、Clear | ロガーのシンクとして実装 |
| Lighting | 環境（空・太陽・環境光の強さ）、Realtime GI（SCGI の状態とキャッシュ使用率） | ベイク機能は持たない |
| Render Pipeline Asset | URP Asset 相当：Rendering Path、HDR、Render Scale、Upscaler、Shadows、Post-processing（Grading Mode / LUT Size）、Renderer Features 一覧 | アセットとして保存 |
| Rendering Debugger | マテリアル / ライティングのデバッグモード、Render Graph Viewer、パスごとの GPU 時間、メモリ | タイムスタンプクエリ |

### 9.3 Unity らしい見た目にするスタイル

| 要素 | 値（案。ワイヤーフレームと同じ） |
|---|---|
| メニュー・ツールバー / タブ列 | `#2B2B2B` / `#262626` |
| パネル / コンポーネントのヘッダ / 入力欄 | `#383838` / `#3E3E3E` / `#2A2A2A` |
| 枠線 / 区切り | `#1A1A1A` |
| 文字 / 補助・無効の文字 | `#D2D2D2` / `#A8A8A8`（パネル上でコントラスト 4.5:1 以上） |
| 選択 / ホバー | `#2C5D87` / `#4A4A4A` |
| フォント | 本文 12〜13px（Inter か Noto Sans JP。日本語グリフ込み）＋ アイコンフォントを MergeMode で統合 |
| 余白 | FramePadding (4, 3)、ItemSpacing (6, 4)、角丸 2px、ウィンドウ枠なし |
| 再生中 | エディタ全体に色を乗せる（Unity の Play Mode Tint） |

- 標準ウィジェット＋スタイル調整で 8 割を再現し、カスタム描画は「コンポーネントのヘッダ」「アセットフィールド」「Vector3 の XYZ ラベル」に絞る。

### 9.4 Inspector の内部設計

- **Reflection**: `REFLECT_COMPONENT(Light, FIELD(type), FIELD(color, Meta::Color{}), FIELD(intensity, Meta::Min{0}), ...)` で型とフィールドを登録する。Range / Min / Tooltip / Header / HideInInspector のメタ情報（Unity の Attribute 相当）を持てるようにする
- **PropertyDrawer レジストリ**: 値の型 → 描画関数。float → `DragFloat`、Clamped → `SliderFloat`、Color → `ColorEdit4`、enum → `Combo`、アセット参照 → アセットスロット、Curve → 自作カーブエディタ
- **CustomEditor レジストリ**: コンポーネント型 → 専用描画（Volume など）。登録が無ければ Reflection で自動描画
- **Undo**: `IsItemActivated()` で変更前の値を退避し、`IsItemDeactivatedAfterEdit()` でコマンドを積む。ドラッグ中の連続変更を 1 回の Undo にまとめる
- 複数選択での同時編集（値が違うときの「—」表示）は v2

### 9.5 シーンとアセット

- Scene は JSON。コンポーネントは Reflection で自動シリアライズ
- アセットは GUID ＋ サイドカーの `.meta`（Unity と同じ方式）。対象は Scene / VolumeProfile / Material / RenderPipelineAsset / テクスチャ / メッシュ
- ファイル監視でシェーダ・Profile・テクスチャをホットリロード

---

## 10. マイルストーンとタスク

### 10.0 書き込み先が重ならないようにする工夫

1. **自己登録**: パネル、PropertyDrawer、CustomEditor、VolumeComponent、RenderFeature、ポストエフェクトはマクロで自己登録する。機能を足すタスクは新しいファイルだけを書けばよい。
2. **骨格タスクがスタブを先に作る**: Deferred Lighting（`Shadows` / `PunctualLights` / `IBL` / `GI` の `.hlsli`）、Uber シェーダ（効果ごとの `.hlsli`）、LUT ビルダー（グレーディング処理ごとの `.hlsli`）、トーンマップ（モードごとの `.hlsli`）。後続タスクはスタブを埋めるだけにする。
3. **同じマイルストーン内のタスクは書き込み先を共有しない**。マイルストーンをまたいで既存ファイルを変える場合は、表に「既存ファイルの変更」と明記する。
4. 1 タスクの目安は「新規ファイル 3〜8 個、検証コマンド 1 回」。

### 10.1 フェーズと推奨順序

```text
Phase 1  Unity 風エディタの見た目         M0 -> M1 -> M2 -> M4-01 -> M4-02
Phase 2  フォトリアルの土台とポストプロセス  M3 -> M4-03 .. M4-06 -> M5
Phase 3  最新 GI（Surface Cache GI）       M6
Phase 4  仕上げ                           M7
```

- **Phase 1 のゴール**: Hierarchy / Inspector / Scene View が動き、Global Volume にオーバーライドを追加・編集・保存できる（エフェクトの描画は Phase 2）。最初に「見た目」まで到達できるよう、Volume のコアと Inspector（M4-01 / M4-02）を M3 より前に置いている。

### 10.2 M0: 画面クリアと三角形（決定済みの最初のゴール）

M0 が完了済みなら状態を「検証済み」にして次へ進む。

| ID | 内容 | 主な書き込み先 | 完了条件 / 検証 | 状態 |
|---|---|---|---|---|
| M0-01 | ソリューション作成、NuGet（Agility SDK 1.620.x / DXC / WinPixEventRuntime）、Agility SDK の export、Win32 ウィンドウ、デバイスとスワップチェーン、画面クリア、Debug Layer | `App/Main.cpp`, `Platform/Window*`, `RHI/Device*`, `RHI/Swapchain*` | クリア色が出る／Debug Layer のエラー・警告 0／起動ログに SDK バージョン 620 | 未着手 |
| M0-02 | 三角形（ルートシグネチャ、PSO、DXC でのコンパイル） | `RHI/Pipeline*`, `Shaders/Triangle.hlsl` | 三角形が出る／スクショを最初の golden として保存 | 未着手 |

### 10.3 M1: RHI と描画基盤

| ID | 内容 | 主な書き込み先 | 完了条件 / 検証 | 状態 |
|---|---|---|---|---|
| M1-01 | フレームリソース（2〜3 in flight）、フェンス、コマンドアロケータのプール、アップロードリング、D3D12MA | `RHI/Frame*`, `RHI/Upload*`, `RHI/Memory*` | 1000 フレーム連続でメモリが増えない／Debug Layer エラー 0 | 未着手 |
| M1-02 | ヘッドレス実行と画像テスト基盤（`--scene --frames --capture`、比較 CLI、`RunTests.bat`） | `App/CommandLine*`, `Tools/ImageDiff/`, `Tests/RunTests.bat` | M0-02 の三角形を CLI 1 回で合否判定できる | 未着手 |
| M1-03 | Bindless（SM 6.6）、Buffer / Texture API、DirectXTex で DDS / PNG 読み込み | `RHI/Descriptor*`, `RHI/Resource*`, `Asset/TextureImporter*` | テクスチャ付き四角形の画像テスト | 未着手 |
| M1-04 | シェーダシステム（DXC ライブラリ、#include、ホットリロード、PSO キャッシュ） | `RHI/Shader*`, `RHI/PSOCache*`, `Platform/FileWatcher*` | 保存から 1 秒以内に反映／エラーをログに出す | 未着手 |
| M1-05 | RenderGraph v1（パス宣言、自動バリア、トランジェント、GPU タイマー） | `RenderGraph/` | 3 パス構成で画像一致／バリア警告 0 | 未着手 |
| M1-06 | glTF のメッシュとマテリアル、カメラ、深度、簡易ライティング | `Asset/GltfImporter*`, `Renderer/BasicRenderer*`, `Shaders/Basic*` | Sponza の画像テスト | 未着手 |

### 10.4 M2: Unity 風エディタ（Hierarchy / Inspector）

| ID | 内容 | 主な書き込み先 | 完了条件 / 検証 | 状態 |
|---|---|---|---|---|
| M2-01 | ImGui（docking 1.93）組み込み、DockBuilder の既定レイアウト、Unity 風スタイル、日本語フォントとアイコンフォント、パネル自己登録の仕組み（中身は空） | `Editor/EditorApp*`, `Editor/Style*`, `Editor/PanelRegistry*`, `Assets/Fonts/` | 既定レイアウトが画面 01 と同じ配置（UI 込みのスクショで画像テスト） | 未着手 |
| M2-02 | ECS（EnTT ラッパ）、Transform 階層、Reflection、Undo コア、選択管理 | `Scene/`, `Reflection/`, `Editor/Undo/`, `Editor/Selection*` | CPU テスト：親子付けとワールド行列、Reflection の列挙、Undo / Redo の往復 | 未着手 |
| M2-03 | Hierarchy パネル（ツリー、選択、D&D、リネーム、作成メニュー、検索） | `Editor/Panels/HierarchyPanel*` | 全操作が Undo できる（コマンド単位の CPU テスト） | 未着手 |
| M2-04 | Inspector パネル（ヘッダ、コンポーネントヘッダ、PropertyDrawer、CustomEditor レジストリ、Add Component）、Light / Camera / MeshRenderer | `Editor/Panels/InspectorPanel*`, `Editor/PropertyDrawers/`, `Scene/Components/{Light,Camera,MeshRenderer}*` | Transform / Light / Camera を編集して Undo できる／画面 03 と同じ見た目 | 未着手 |
| M2-05 | Scene View（RT 表示、フライカメラ、グリッド、ImGuizmo、ビューキューブ、ID バッファでのピッキング、選択アウトライン） | `Editor/Panels/SceneViewPanel*`, `Editor/Gizmos/`, `Renderer/EditorOverlay*`, `Shaders/Editor/` | クリックで選択し、ギズモで動かして Undo できる | 未着手 |
| M2-06 | シーンの保存 / 読込（JSON、GUID と .meta）、Project パネル、Console パネル | `Scene/Serialization*`, `Asset/AssetDatabase*`, `Editor/Panels/{Project,Console}Panel*` | 保存 → 読込の往復で差分なし（CPU テスト） | 未着手 |

### 10.5 M3: PBR ライティング

| ID | 内容 | 主な書き込み先 | 完了条件 / 検証 | 状態 |
|---|---|---|---|---|
| M3-01 | GBuffer（URP 準拠）、Lit マテリアル、BRDF、Deferred Lighting の骨格（`Shadows` / `PunctualLights` / `IBL` / `GI` はスタブ）、モーションベクトル、物理カメラの固定露出、暫定トーンマップ | `Renderer/Passes/{GBuffer,DeferredLighting}*`, `Shaders/Lit/`, `Shaders/Common/BRDF.hlsli`, `Shaders/Lighting/*.hlsli` | ホワイトファーネステスト、画像テスト | 未着手 |
| M3-02 | クラスタードライトカリング、Point / Spot、Forward+ の透明パス | `Renderer/Passes/{LightCulling,Transparent}*`, `Shaders/Lighting/PunctualLights.hlsli`, `Shaders/Lighting/Clustered*` | 1024 灯シーンの画像テスト | 未着手 |
| M3-03 | 影（CSM 4 分割と安定化、シャドウアトラス、PCF） | `Renderer/Passes/Shadows*`, `Shaders/Lighting/Shadows.hlsli`, `Shaders/Shadow/` | 影テストシーンの画像テスト | 未着手 |
| M3-04 | 大気散乱の空、環境キューブの再生成、鏡面プリフィルタ、SH9、DFG LUT、Reflection Probe、Physically Based Sky オーバーライド | `Renderer/Passes/Sky*`, `Renderer/IBL*`, `Shaders/Sky/`, `Shaders/Lighting/IBL.hlsli`, `Volume/Overrides/PhysicallyBasedSky.h` | 太陽高度 3 パターンの画像テスト／SH9 が CPU 参照実装と一致 | 未着手 |

### 10.6 M4: Volume フレームワークとポストプロセス v1

| ID | 内容 | 主な書き込み先 | 完了条件 / 検証 | 状態 |
|---|---|---|---|---|
| M4-01 | Volume コア（Parameter 型一式、VolumeComponent の自己登録、Profile、Manager / Stack、ブレンド、Default Profile）、`Volume` ECS コンポーネント | `Volume/`, `Scene/Components/Volume*`, `Tests/Unit/VolumeTests*` | CPU テスト：Global / Local の重なり、priority、weight、blendDistance、override の有無 | 未着手 |
| M4-02 | Volume の Inspector（ALL / NONE、override 行、⋮ メニュー、Add Override、Profile の New / Clone / 保存）、Local Volume のギズモ、テスト用のダミーオーバーライド 2 種 | `Editor/VolumeEditor*`, `Editor/PropertyDrawers/VolumeParameterDrawer*`, `Editor/Gizmos/VolumeGizmo*`, `Volume/Overrides/Dummy*.h` | 画面 02 と同じ UI／編集 → 保存 → 読込の往復（CPU テスト） | 未着手 |
| M4-03 | PP パイプライン骨格（PostProcessPass、Uber / Final、効果ごとのスタブ）、LUT ビルダー（処理ごとのスタブ）、Tonemapping（全モードの enum、Neutral / ACES を実装）、Color Adjustments、White Balance、ディザ | `Renderer/PostProcess/{PostProcessPass,LutBuilder}*`, `Shaders/PostProcess/{Uber,Final,LutBuilder}.hlsl`, `Shaders/PostProcess/{Uber,Grading,Tonemap}/*.hlsli`, `Volume/Overrides/{Tonemapping,ColorAdjustments,WhiteBalance}.h` | GPU で焼いた LUT が CPU 参照実装と一致／画像テスト | 未着手 |
| M4-04 | Bloom、Vignette、Chromatic Aberration、Lens Distortion、Film Grain | `Renderer/PostProcess/Bloom*`, `Shaders/PostProcess/Bloom*.hlsl`, `Shaders/PostProcess/Uber/{Vignette,ChromaticAberration,LensDistortion,BloomComposite}.hlsli`, `Shaders/PostProcess/Final/FilmGrain.hlsli`, 各オーバーライド | エフェクト単体ごとの画像テスト | 未着手 |
| M4-05 | Exposure（Fixed / Automatic Histogram / Physical Camera） | `Renderer/PostProcess/Exposure*`, `Shaders/PostProcess/Histogram*.hlsl`, `Volume/Overrides/Exposure.h` | 明暗 2 シーンで、読み戻した EV が期待値に収束 | 未着手 |
| M4-06 | Channel Mixer / Lift Gamma Gain / Shadows Midtones Highlights / Split Toning / Color Curves / Color Lookup、カーブエディタ | `Shaders/PostProcess/Grading/*.hlsli`（スタブを埋める）, 各オーバーライド, `Editor/Widgets/CurveEditor*`, `Editor/PropertyDrawers/CurveDrawer*` | LUT が CPU 参照実装と一致 | 未着手 |

### 10.7 M5: TAA・画面空間エフェクト・最新トーンマップ

| ID | 内容 | 主な書き込み先 | 完了条件 / 検証 | 状態 |
|---|---|---|---|---|
| M5-01 | ジッタ、TAA（YCoCg の近傍クリップ、履歴の再投影） | `Renderer/PostProcess/TAA*`, `Shaders/PostProcess/TAA.hlsl`, `Renderer/Camera/Jitter*` | 静止カメラの時間安定性テスト、画像テスト | 未着手 |
| M5-02 | Depth of Field（Gaussian / Bokeh）、Motion Blur、Panini Projection | `Renderer/PostProcess/{DepthOfField,MotionBlur,Panini}*`, 各シェーダ, 各オーバーライド | 画像テスト | 未着手 |
| M5-03 | Screen Space Lens Flare | `Renderer/PostProcess/LensFlare*`, `Shaders/PostProcess/LensFlare*.hlsl`, オーバーライド | 画像テスト | 未着手 |
| M5-04 | Hi-Z、GTAO、SSR とオーバーライド 2 種（既存ファイルの変更: `Shaders/Lighting/IBL.hlsli` で SSR を合成） | `Renderer/Passes/{HiZ,GTAO,SSR}*`, `Shaders/ScreenSpace/`, `Volume/Overrides/{ScreenSpaceAmbientOcclusion,ScreenSpaceReflection}.h` | 画像テスト | 未着手 |
| M5-05 | ACES 2.0（OCIO でベイクした LUT）、AgX、Khronos PBR Neutral、HDR10 / scRGB 出力（既存ファイルの変更: `RHI/Swapchain*`） | `Shaders/PostProcess/Tonemap/*.hlsli`（スタブを埋める）, `Shaders/PostProcess/OutputEncode.hlsli`, `Assets/LUTs/`, `Tools/BakeAcesLut.bat` | PBR Neutral は公式サンプル実装と、ACES 2.0 は OCIO の出力と数値で一致 | 未着手 |

### 10.8 M6: Surface Cache GI

| ID | 内容 | 主な書き込み先 | 完了条件 / 検証 | 状態 |
|---|---|---|---|---|
| M6-01 | DXR 基盤（BLAS / TLAS の構築と更新、ジオメトリとマテリアルの bindless 参照、RayQuery の影で動作確認） | `RHI/Raytracing*`, `Renderer/RayTracingScene*`, `Shaders/RT/{Common.hlsli,ShadowTest.hlsl}` | RT の影とシャドウマップの影の差が許容値内 | 未着手 |
| M6-02 | リファレンス・パストレーサ（プログレッシブ、間接拡散のみの出力モード付き） | `Renderer/PathTracer*`, `Shaders/RT/PathTracer.hlsl` | 4096 spp の Cornell Box / Sponza 正解画像を保存 | 未着手 |
| M6-03 | SCGI v1：キャッシュ本体（キー / ハッシュ、Allocate / Schedule / Trace / Evict、無限バウンス、Distance Fallback）、SurfaceCacheGI オーバーライド、RenderFeature | `Renderer/GI/SurfaceCache*`, `Shaders/GI/SurfaceCache/{Common.hlsli,Allocate,Schedule,Trace,Evict}.hlsl`, `Volume/Overrides/SurfaceCacheGI.h` | CPU テスト（キーとハッシュ）＋ 読み戻しテスト（赤い壁付近の床パッチの R/G） | 未着手 |
| M6-04 | SCGI v2：Resolve（補間・À-Trous・時間累積・アップサンプル）、ライティングへの合成（`GI.hlsli` のスタブを埋める）、Quality プリセット | `Renderer/GI/SurfaceCacheResolve*`, `Shaders/GI/SurfaceCache/{Resolve,Denoise,Temporal,Upsample}.hlsl`, `Shaders/Lighting/GI.hlsli` | パストレーサとの相対誤差と時間安定性（§11.3） | 未着手 |
| M6-05 | Lighting ウィンドウ、GI のデバッグビュー（Cell Index / Irradiance / Sample Count / Patch Age / Hash Occupancy / Ray 可視化） | `Editor/Panels/LightingPanel*`, `Editor/Debug/GIDebug*`, `Shaders/GI/SurfaceCache/Debug.hlsl` | 各ビューの画像テスト／画面 04 と同じ UI | 未着手 |
| M6-06 | （ストレッチ）DXR 非対応 GPU 向け compute フォールバック、Lumen 風カード方式の調査と試作 | `Renderer/GI/Fallback/` | 調査メモと試作 | 未着手 |

### 10.9 M7: 仕上げと将来課題

| ID | 内容 | 主な書き込み先 | 完了条件 / 検証 | 状態 |
|---|---|---|---|---|
| M7-01 | Rendering Debugger（デバッグモード、Render Graph Viewer、パスごとの GPU 時間、メモリ） | `Editor/Panels/RenderingDebuggerPanel*`, `Renderer/Debug/` | 各デバッグモードの画像テスト／画面 05 と同じ UI | 未着手 |
| M7-02 | アップスケーラ（自前 TAAU → FSR / DLSS / XeSS を優先順位リストで選択） | `Renderer/PostProcess/Upscaler*` | 画像テストと性能計測 | 未着手 |
| M7-03 | 性能：Async Compute（SCGI / GTAO）、Enhanced Barriers、SER の試験（既存ファイルの変更が多いので、着手時にタスクを分割する） | 複数 | PIX で前後を記録 | 未着手 |

将来課題（計画外）:
- **C# スクリプティング**: .NET をホストし、ECS コンポーネントを C# で定義できるようにする。Reflection のメタデータをそのまま C# 側に公開できる形にしておく
- **自作 ECS への置き換え**: `Scene` / `Entity` ラッパの内側だけを差し替える
- Work Graphs、メッシュシェーダ、Vulkan 対応

---

## 11. 検証

### 11.1 検証のレベル

検証はコストが高いので、安いレベルで済むように設計し、目視はマイルストーンの最後だけにする。

| レベル | 内容 | コスト | いつ |
|---|---|---|---|
| L0 | ビルド ＋ D3D12 Debug Layer（必要に応じて GPU-Based Validation）でエラー 0 | 低 | 毎タスク |
| L1 | CPU 単体テスト（doctest）：Volume のブレンド、Reflection / シリアライズの往復、Undo、ハッシュ関数、LUT の CPU 参照実装 | 低 | 毎タスク |
| L2 | ヘッドレス画像テスト：テストシーンを N フレーム描画して golden と比較 | 中 | 描画が変わるタスク |
| L3 | 目視と PIX キャプチャ | 高 | マイルストーンの最後だけ |

- `Tests/RunTests.bat` 1 回で L0〜L2 をまとめて実行し、結果を 1 つのテキストに出す（ツール呼び出し 1 回で検証が終わる）

### 11.2 テストシーン

| シーン | 目的 |
|---|---|
| `test_triangle` / `test_textured_quad` | RHI の基本 |
| `test_furnace` | 白い球を一様な白い環境に置く。エネルギー保存の確認 |
| `test_cornell_box` | GI の色の回り込み、パストレーサとの比較 |
| `test_sponza` | 総合（影・IBL・GI・PP） |
| `test_volume_blend` | Global と Local の重なり、priority、blendDistance |
| `test_pp_<effect>` | エフェクト単体 |

### 11.3 許容値（初期値）

| テスト | 指標 | 許容値 |
|---|---|---|
| Volume ブレンド（CPU） | 期待値との差 | ≤ 1e-5 |
| シリアライズの往復 | 差分 | 完全一致 |
| LUT（GPU と CPU 参照実装） | 各チャンネルの最大誤差 | ≤ 2/255 |
| 画像テスト（決定的なパス、同じマシン） | 平均絶対誤差 / 最大誤差 | ≤ 1/255 / ≤ 8/255 |
| ホワイトファーネス | 球と背景の輝度差 | ≤ 2% |
| PBR Neutral / ACES 2.0 | 公式実装・OCIO 出力との最大誤差 | ≤ 2/255 |
| SCGI とパストレーサ（Cornell Box、間接拡散のみ、収束後） | 相対平均誤差 | ≤ 15% |
| SCGI の時間安定性（静止カメラ 60 フレーム） | 画素ごとの標準偏差の平均（相対） | ≤ 2% |
| SCGI の色の回り込み（CPU 読み戻し） | 赤い壁付近の床パッチの R/G | ≥ 1.2 |

- 許容値はすべて初期値。変えるときは先にこの表を書き換え、理由を下に追記してから実装・テストを直す
- GPU やドライバが変わったら golden を作り直し、その記録もここに残す

#### 許容値・golden の変更履歴

| 日付 | 対象 | 変更内容 | 理由 |
|---|---|---|---|
| — | — | — | — |

---

## 12. リスクと対策

| リスク | 影響 | 対策 |
|---|---|---|
| SCGI の難しさ（デバッグしにくい） | 大 | 先にパストレーサ（正解）と読み戻しテストを作る。v1 はキャッシュ本体だけに絞る |
| DXR 必須 | 中 | 開発機の前提として明記。フォールバックはストレッチ |
| ImGui で Unity の見た目を再現する工数 | 中 | 標準ウィジェットとスタイルで 8 割。カスタム描画は 3 か所に限定（§9.3） |
| スコープの肥大 | 大 | フェーズごとに「やらないこと」を守る。P2 の機能は後回し |
| Rider + C++ のビルド環境 | 小 | MSVC ツールセットと Windows SDK を入れる。vcxproj のまま NuGet を使う |
| Agility SDK の配置ミス（起動はするが新機能が無効） | 小 | exe の隣の `D3D12\` に D3D12Core.dll、`D3D12SDKVersion` と `D3D12SDKPath` を export、起動時に実際のバージョンをログに出す |
| 64bit アトミック非対応の GPU | 小 | 32bit キー 2 本で代替 |

---

## 13. 参考資料

### Unity
- Surface Cache GI Preview（Unity Discussions, 2026-05-20）: https://discussions.unity.com/t/surface-cache-gi-preview/1720494
- Surface Cache GI Volume Override reference（Unity 6.7）: https://docs.unity.com/en-us/engine/6000.7/manual/lighting-overview/lighting/surface-cache-gi-volume-override-reference
- Preview of Screen Space Reflections for URP: https://discussions.unity.com/t/preview-of-screen-space-reflections-for-urp/1721494
- Preview of URP GTAO: https://discussions.unity.com/t/preview-of-urp-ground-truth-ambient-occlusion-gtao/1724061
- URP Post-processing Volume Overrides（6.7）: https://docs.unity.com/en-us/engine/6000.7/manual/post-processing-and-full-screen-effects/urp/effect-list
- Unity 6.5 の新機能（CG Channel）: https://www.cgchannel.com/2026/06/unity-releases-unity-6-5-discover-5-key-features-for-cg-artists/

### DirectX / ライブラリ
- DirectX 12 Agility SDK Downloads: https://devblogs.microsoft.com/directx/directx12agility/
- Shader Model 6.9 Retail（DirectX Developer Blog, 2026-02-26）: https://devblogs.microsoft.com/directx/shader-model-6-9-retail-and-more/
- Dear ImGui: https://github.com/ocornut/imgui
- ImGuizmo: https://github.com/CedricGuillemet/ImGuizmo
- D3D12 Memory Allocator: https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator
- EnTT: https://github.com/skypjack/entt

### GI
- Lumen（SIGGRAPH 2022 Advances, Wright ほか）: https://advances.realtimerendering.com/s2022/SIGGRAPH2022-Advances-Lumen-Wright%20et%20al.pdf
- GIBS（EA SEED, SIGGRAPH 2021）: https://www.ea.com/seed/news/siggraph21-global-illumination-surfels
- SHARC: https://github.com/NVIDIA-RTX/SHARC
- kajiya の GI 解説: https://github.com/EmbarkStudios/kajiya/blob/main/docs/gi-overview.md

### 色・ポストプロセス・ライティング
- ACES 2.0: https://docs.acescentral.com/background/about-aces-2/
- OCIO 2.5（ACES 2.0 の組み込み config）: https://opencolorio.readthedocs.io/en/latest/releases/ocio_2_5.html
- Khronos PBR Neutral: https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral
- Hillaire 2020, A Scalable and Production Ready Sky and Atmosphere Rendering Technique: https://sebh.github.io/publications/egsr2020.pdf
- XeGTAO（GTAO の DX12 実装）: https://github.com/GameTechDev/XeGTAO
- Next Generation Post Processing in Call of Duty: Advanced Warfare（Bloom / DoF / Motion Blur）: http://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare

---

## 付録 A: ワイヤーフレームの画面一覧

| # | 画面 | 対応タスク |
|---|---|---|
| 01 | エディタ全体（Hierarchy / Scene / Inspector / Project / Console） | M2-01, M2-05 |
| 02 | Inspector：Global Volume（オーバーライド編集と Add Override メニュー） | M4-02 |
| 03 | Inspector：Directional Light と Add Component の検索 | M2-04 |
| 04 | Lighting ウィンドウと Surface Cache GI のデバッグビュー | M6-05 |
| 05 | Rendering Debugger（Render Graph Viewer とパスごとの GPU 時間） | M7-01 |

ワイヤーフレーム: [DX12エンジン エディタ ワイヤーフレーム](https://claude.ai/artifact/HLN1nCvjjvT2yUEp4bVsqV)

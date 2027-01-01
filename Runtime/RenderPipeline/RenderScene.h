#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Guid.h"
#include "Core/Math.h"
#include "Core/PhysicalCamera.h"
#include "Core/Reflection/ValueTypes.h"
#include "RenderPipeline/AntiAliasingMode.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/ReflectionProbeData.h"
#include "RenderPipeline/Volume/VolumeInput.h"

namespace SDEngine::RenderPipeline
{
    // モデルの指定が無い印（RenderMaterialRef で、メッシュのプリミティブが持つマテリアルをそのまま使う）。
    constexpr uint32_t NO_MODEL = 0xFFFFFFFFu;

    // 描画項目のマテリアル 1 つ分の指定。model と material は、RenderScene を読む側が持つモデルの表の番号と、
    // そのモデルのマテリアルの番号。model が NO_MODEL のときは、プリミティブが持つマテリアルを使う。
    //
    // asset は、.mat（Lit マテリアル）を {guid, fileID} で指すとき。guid が 0 でなければ、model と material
    // より先にこちらを使う（MaterialCache が引く）。
    struct RenderMaterialRef
    {
        uint32_t model = NO_MODEL;
        uint32_t material = 0;
        AssetRef asset;
        // VRM の MToon マテリアル。model と material は MToonMaterialDesc
        // の表（VrmModel::materials）の番号でもある。 ToonDrawList がこの印で MToon の描画項目を集める。
        bool mtoon = false;
    };

    // メッシュを描く項目 1 つ分。model と mesh は、RenderScene を読む側が持つモデルの表の番号と、そのモデルの中の
    // メッシュの番号。マテリアルは RenderScene::materials の material_first から material_count 個で、
    // プリミティブの並びに対応する（足りない分は、プリミティブが持つマテリアル）。
    struct RenderMeshItem
    {
        Matrix4x4 world;
        // 前のフレームのワールド行列（モーションベクトル用）。前のフレームに無かったエンティティは world と同じ。
        Matrix4x4 previous_world;
        uint32_t model = 0;
        uint32_t mesh = 0;
        uint32_t material_first = 0;
        uint32_t material_count = 0;
        // エディタで選んでいるエンティティのメッシュか（選択アウトラインの対象）。
        bool selected = false;
        // ID バッファに書くエンティティの番号。0 は無し（ID バッファに描かない）。番号から GUID への
        // 対応は、Scene が持つ（RenderPipeline は Scene を参照しない）。
        uint32_t entity_index = 0;
        // スキニング。bone_count が 0 でなければ、RenderScene::bone_matrices の bone_first から
        // bone_count 個が、JOINTS の番号で引く行列（逆バインド行列 × ボーンのワールド行列 ×
        // メッシュのワールド行列の逆）。
        uint32_t bone_first = 0;
        uint32_t bone_count = 0;
    };

    enum class RenderLightType : int32_t
    {
        Spot,
        Directional,
        Point,
    };

    // 光 1 つ分。to_light は、面から光源へ向かう単位ベクトル（Directional のとき。Point と Spot は position
    // から求める）。 color は線形 RGB、intensity は物理単位（Directional は lux、Point と Spot は lm）。
    struct RenderLight
    {
        RenderLightType type = RenderLightType::Directional;
        Float3 position = {0, 0, 0};
        Float3 to_light = {0, 1, 0};
        Float3 color = {1, 1, 1};
        float intensity = 1.0f;
        bool cast_shadows = false;
        // 影の深度バイアスと法線バイアス（Light の Depth Bias と Normal
        // Bias。シャドウマップのテクセルの大きさの倍数）。
        float depth_bias = 1.0f;
        float normal_bias = 1.0f;
        // Point と Spot の届く距離（m）と、Spot の外側と内側の角度（度。全角）。Directional は使わない。
        float range = 10.0f;
        float spot_angle = 30.0f;
        float inner_spot_angle = 21.80208f;
        // ID バッファのアイコンに書くエンティティの番号（0 は無し）。
        uint32_t entity_index = 0;
    };

    struct RenderCamera
    {
        Camera camera;
        // 前のフレームの同じカメラ（モーションベクトル用）。無いときは camera と同じものとして扱う。
        std::optional<Camera> previous_camera;
        // この Camera に効く Volume の Layer。
        uint32_t volume_mask = 0xFFFFFFFFu;
        // 物理カメラの値（露出を決める）。Scene::Camera から RenderExtractSystem が写す。
        float aperture = DEFAULT_CAMERA_APERTURE;
        float shutter_speed = DEFAULT_CAMERA_SHUTTER_SPEED;
        float iso = DEFAULT_CAMERA_ISO;
        // Final パスのディザ。Scene::Camera から写す。
        bool dithering = false;
        // Scene::Camera から写す。C++ で組むテストの絵を変えないため、既定は None。
        AntiAliasingMode anti_aliasing = AntiAliasingMode::None;
        // Tag が MainCamera のカメラ。Game View はこれだけを描く。
        bool is_main = false;
        // 背景。solid_background が true なら、空があっても background_color（リニア RGB）で塗る。
        // false（Skybox）なら、空が無いときだけ塗る。Scene::Camera から RenderExtractSystem が写す。
        // 半透明の段の前に Scene Color へ書く。露出は掛けない。トーンマップなどのポストプロセスは掛かる。
        bool solid_background = false;
        Float3 background_color = {DEFAULT_CAMERA_BACKGROUND_R, DEFAULT_CAMERA_BACKGROUND_G,
                                   DEFAULT_CAMERA_BACKGROUND_B};
    };

    // Rendering Debugger の Volume パネルの Camera の候補 1 つ分。ECS のカメラのほか、Scene View
    // のカメラ（EditorLink のビューのカメラ）も、名前、位置、Volume Mask を決めて足せる。
    struct RenderCameraEntry
    {
        // ECS のカメラのエンティティ（名前は、パネルが GUID で引く）。
        Guid entity;
        // ECS に無いカメラ（Scene View）の名前。文字列リテラルなど、ずっと生きているものを指す。空なら entity で引く。
        // 文字列を持たないのは、毎フレームの確保を避けるため。
        std::string_view fixed_name;
        Float3 position = {0, 0, 0};
        // Scene View のカメラは全 Layer（0xFFFFFFFF）にする。
        uint32_t volume_mask = 0xFFFFFFFFu;
        // ID バッファのアイコンに書くエンティティの番号（0 は無し）。
        uint32_t entity_index = 0;
    };

    enum class RenderAudioIconKind : uint32_t
    {
        Source,
        Listener,
    };

    // Scene View に出す、音の部品のアイコン 1 つ分。
    struct RenderAudioIcon
    {
        RenderAudioIconKind kind = RenderAudioIconKind::Source;
        Float3 position = {0, 0, 0};
        // ID バッファのアイコンに書くエンティティの番号（0 は無し）。
        uint32_t entity_index = 0;
    };

    // 描画用のデータのスナップショット。RenderGraph のパスはこれだけを読み、ECS を直接見ない。
    // ECS から作るのは Runtime.exe の RenderExtractSystem（RenderPipeline は Scene を参照しない）。
    // コンテナは使い回し、Clear は容量を残す（定常状態でヒープを確保しない）。
    struct RenderScene
    {
        std::vector<RenderMeshItem> meshes;
        std::vector<RenderMaterialRef> materials;
        // スキニングの行列（RenderMeshItem::bone_first から bone_count 個）。
        std::vector<Matrix4x4> bone_matrices;
        std::vector<RenderLight> lights;
        // 描画に使う Camera。無いときは何も描かない。
        std::optional<RenderCamera> camera;
        std::vector<VolumeInput> volumes;
        // エディタで選んでいるエンティティの Collider の形（Scene View の線）。
        std::vector<ColliderGizmoInput> colliders;
        // エディタで選んでいる Audio Source の、Min Distance と Max Distance の球（Scene View の線）。
        std::vector<ColliderGizmoInput> audio_ranges;
        // エディタで選んでいる Particle System の、粒の出る形（Scene View の線）。
        std::vector<ColliderGizmoInput> particle_shapes;
        // Audio Source と Audio Listener のアイコン。ライト、カメラ、Volume のアイコンが出るエンティティは入れない。
        std::vector<RenderAudioIcon> audio_icons;
        // Volume パネルの Camera の候補（有効でアクティブな ECS のカメラ。Tag が MainCamera のものを先頭にする）。
        std::vector<RenderCameraEntry> cameras;
        // Game View の Camera 欄に出すメインカメラの名前（無ければ空）。容量は使い回す。
        std::string main_camera_name;
        // 太陽（最も明るい Directional Light。無ければ空）。lights にも同じ光が入っている。
        std::optional<RenderSun> sun;
        // Reflection Probe（Hierarchy の順）。
        std::vector<ReflectionProbeData> reflection_probes;
        // 粒（部品ごとに、出た順で続けて入れる）と、Particle System ごとの範囲。
        std::vector<ParticleDrawData> particles;
        std::vector<ParticleBatch> particle_batches;
        // 一様な環境（テスト用。ホワイトファーネス）。値があれば、空と環境光は全方向でこの放射輝度になり、太陽円盤は描かない。
        std::optional<Float3> uniform_environment;
        // 環境光（線形 RGB）。簡易ライティング（Deferred 描画の骨格まで）が使う仮のもの。
        Float3 ambient = {0.1f, 0.1f, 0.1f};
        // 前のフレームからの経過時間（秒。露出の適応に使う）。RenderExtractSystem が毎フレーム入れる。入れない呼び出し
        // （テスト）は 1/60 秒（Scene の STEP_DELTA_SECONDS と同じ値。RenderPipeline は Scene を参照しない）。
        float delta_seconds = 1.0f / 60.0f;
        // Lighting ウィンドウの Environment（RenderSettings）。拡散 IBL（SH9）に掛ける強さ（0〜8）と、鏡面
        // IBL と Reflection Probe に掛ける強さ（0〜1）。
        float environment_intensity = 1.0f;
        float reflection_intensity = 1.0f;

        // 中身を空にする。確保した容量は残す。ambient は変えない。
        void Clear() noexcept;
    };

    // 背景を塗る色（リニア RGB）。値が無ければ、空を描いたままにする。カメラが無いときは塗らない。
    [[nodiscard]] std::optional<Float3> ResolveBackgroundColor(const RenderScene& scene) noexcept;
}

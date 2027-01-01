#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontLibrary.h"
#include "Runtime/AudioClipLibrary.h"
#include "Runtime/AudioMixerLibrary.h"
#include "Core/InputCollector.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "RenderGraph/GpuTimer.h"
#include "RenderGraph/PassTimingAverager.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/TransientResourcePool.h"
#include "RenderHardwareInterface/BarrierMode.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/GpuMarkers.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/EditorMeshRenderer.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderPipeline/FrameStatistics.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/TemporalAA/TemporalHistory.h"
#include "RenderPipeline/TextureUploader.h"
#include "RenderPipeline/Upscale/UpscaleSettings.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "Runtime/AnimationLibrary.h"
#include "Runtime/PhysicsMaterialLibrary.h"
#include "Runtime/PhysicsMeshLibrary.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/SceneAssetLoader.h"
#include "Runtime/UnusedAssetRelease.h"
#include "Runtime/UiContentLibrary.h"
#include "Runtime/TestScenes.h"
#include "Runtime/TestScenes/TestSceneCommon.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/SystemRunner.h"

namespace SDEngine::TestScenes
{
    // ECS のテストシーン（Tests/Scenes/<名前>.scene）を描くときの違い。
    struct EcsSceneOptions
    {
        std::string_view scene_file;
        uint32_t width = 0;
        uint32_t height = 0;
        Float3 ambient;
        // 値があれば一様な環境（RenderScene::uniform_environment。ホワイトファーネス用）。
        std::optional<Float3> uniform_environment;
        // GUID の表を作るフォルダ（Tests/Data の下）。内蔵アセットだけを使うシーンは、空のまま。
        std::string_view asset_folder;
        // リポジトリ直下からの相対の走査先（同梱の資材。例:
        // Samples/Demo/Assets/Characters/...）。空でなければ、表の根を リポジトリ直下にし、asset_folder と --asset-root
        // は Tests/Data の下として足す。
        std::string_view repo_asset_folder;
        // repo_asset_folder に足す、もう 1 つのリポジトリ直下からの走査先（モーションなど）。空なら足さない。
        std::string_view extra_repo_asset_folder;
        // true なら、--editor-overlay が無くても、エディタ用の表示を描く。
        bool always_editor_overlay = false;
        // true なら、UI を画面に重ねず、Scene View と同じに、板として 3D 空間に出す。UI の画面の大きさは
        // 1920×1080 に固定する。--editor-overlay では切り替えない（ヒープの確保の計測も、その印を使うため）。
        bool ui_as_board = false;
        // true なら、Scene View と同じ UI の枠とつまみを描く（エディタ用の表示を描くときだけ）。
        bool ui_handles = false;
        // 選ぶエンティティの GUID（--editor-overlay の値が無いときの既定）。指す配列は、呼ぶ側が static constexpr
        // で持つ。
        std::span<const std::string_view> default_selections;
        // false なら、選択アウトラインを描かない。
        bool draw_selection_outline = true;
        // false なら、Local Volume のギズモを描かない（test_overlay の画像は、Volume
        // のギズモを含めない）。
        bool draw_volume_gizmos = true;
        // 空でなければ、Tests/Data/VolumeProfile/ のこの .volumeprofile を Default Profile にして、ポストプロセスの
        // VolumeStack を作る（test_pp_*）。空なら Deferred 描画の内部の既定（PBR Neutral）を使う。
        std::string_view default_volume_profile;
        // true なら、default_volume_profile をリポジトリ直下からの相対で読む（Assets/Settings/ の Default
        // Profile）。
        bool default_volume_profile_from_repo = false;
        // シーンの Volume が指す Volume Profile（リポジトリ直下からの相対。Volume の m_Profile と同じ文字列）。
        // 空なら、Volume は Profile 無しで描く（今までの画像を変えない）。
        std::string_view volume_profile;
        // true なら、シーンの Volume をカメラの位置と Volume Mask でブレンドして、ポストプロセスの VolumeStack
        // を作る（test_pp_* の Global Volume）。false なら、シーンの Volume
        // はポストプロセスに使わない。
        bool post_process_from_scene_volumes = false;
        // true なら Stopped で回す（Play のシステムを動かさず、Time Of Day
        // の時刻を進めない）。
        bool is_stopped = false;
        // フレーム 0 で、再生中の入力として渡すイベント。空でなければ、再生中の入力を付けてシステムを回す
        // （UI の部品が、マウスの位置とボタンから状態を作る）。空なら、入力を渡さない。
        std::span<const InputEvent> play_events;
    };

    // 描画は Render Graph のパス（Clear、Scene）で行い、GpuTimer を通す。出力先は ImportTexture で
    // 宣言し、ヘッドレスの描画先を SetImportedTexture で結ぶ。後のまとまりの描画のパスは、この組み立てに足す。
    // request.pass_timings があれば、毎フレームの GPU の完了を待って読み、捨てたあとの窓の平均を返す。
    Result<TestSceneImage> RenderEcsScene(Rhi::Device& device, const TestSceneRequest& request,
                                          const EcsSceneOptions& options);

    // --scene の ECS のシーンを 1 回描くあいだの状態。段は Load、CreateRenderer、CreateReadbacks、PrepareFrames、
    // フレームごとの 3 つ（AdvanceScene、RecordFrame、CollectFrame）、Finish の順に呼ぶ。
    class EcsSceneRun
    {
      public:
        // request と options は、このクラスより長く生きていること。
        EcsSceneRun(Rhi::Device& device, const TestSceneRequest& request, const EcsSceneOptions& options);
        ~EcsSceneRun();
        // Volume の Profile を渡すラムダと、library などの参照が、メンバの番地を持つ。
        EcsSceneRun(const EcsSceneRun&) = delete;
        EcsSceneRun& operator=(const EcsSceneRun&) = delete;
        EcsSceneRun(EcsSceneRun&&) = delete;
        EcsSceneRun& operator=(EcsSceneRun&&) = delete;

        [[nodiscard]] Result<void> Load();
        [[nodiscard]] Result<void> CreateRenderer();
        [[nodiscard]] Result<void> CreateReadbacks();
        [[nodiscard]] Result<void> PrepareFrames();
        [[nodiscard]] Result<void> AdvanceScene(uint32_t frame);
        [[nodiscard]] Result<void> RecordFrame(uint32_t frame);
        [[nodiscard]] Result<void> CollectFrame(uint32_t frame);
        [[nodiscard]] Result<TestSceneImage> Finish();

      private:
        // graph に 1 フレームのパスを足す。RecordFrame が呼ぶ。
        [[nodiscard]] Result<void> BuildFrameGraph(uint32_t frame);
        // スクリプトの依頼でシーンを切り替えられるように、SceneManager を system_runner につなぐ。
        // root は、書き出すシーンの一覧とシーンのファイルを引く根。start_scene は、root からの / 区切りのパス。
        void ConnectSceneManager(const std::filesystem::path& root, std::string start_scene);
        // 前のシーンのエンティティに結びつく値を、切り替えたあとのシーンに合わせる。
        void ResetSwitchedState();
        // 裏で読むシーンのアセットの転送を進める。frames の BeginFrame のあとで呼ぶ。
        void UpdateScenePreload();
        [[nodiscard]] Scene::SceneReadSources MakeReadSources(const std::filesystem::path& root) const;
        // --indirect-diffuse-frames で、線形の色を集めるフレームか。
        [[nodiscard]] bool KeepsLinearFrame(uint32_t frame) const;

        // 宣言の順が、壊す順（逆順）を決める。GPU に載せたモデルは uploader より先に壊す。
        Rhi::Device& device;
        const TestSceneRequest& request;
        const EcsSceneOptions& options;
        uint32_t width = 0;
        uint32_t height = 0;
        // Render Scale が 1 未満なら、GBuffer から TAA の手前までを内部解像度で描き、TAAU で width x height にする。
        bool upscaling = false;
        RenderPipeline::Uint2 internal_size;
        // GUID の表のパスは project_root からの相対。
        std::filesystem::path project_root;
        // 相対のパス（Volume Profile、Render Pipeline Asset）を引く根。
        std::filesystem::path repo_root;
        Asset::AssetRegistry registry;
        // Text のフォントを引く。registry を参照するので、それより後に宣言して先に壊す。
        std::optional<Asset::FontLibrary> font_library;
        // Layout Group に、Text と Image の望ましい大きさを返す。font_library を参照するので、それより後に宣言する。
        std::optional<UiContentLibrary> ui_content;
        // 音を引く。registry を参照するので、それより後に宣言して先に壊す。
        std::optional<AudioClipLibrary> audio_clip_library;
        std::optional<AudioMixerLibrary> audio_mixer_library;
        // スクリプトの .h の GUID を、シーンごとの表に無いときに引く表。script_source が参照する。
        Asset::AssetRegistry script_registry;
        // シーンの切り替えでも使うので、Load のあとも残す。
        Asset::PrefabTextSource prefab_source;
        Asset::ScriptTypeSource script_source;
        // Load で 1 回だけ読む。ファイルの変更は見ない。
        Asset::BuildSceneList build_scenes;
        // system_runner が指すので、それより先に宣言して後に壊す。
        Scene::SceneManager scene_manager;
        Scene::Scene scene;
        std::optional<Scene::SystemRunner> system_runner;
        // このフレームの先頭で、シーンを切り替えたか。RecordFrame が、描画の履歴を捨てるために見る。
        bool switched_this_frame = false;
        // options.play_events があるときだけ、システムに渡す。
        Scene::PlayInput play_input;
        RenderExtractContext& extract;
        std::optional<RenderPipeline::VolumeProfile> volume_profile;
        RenderPipeline::VolumeStack volume_stack;
        RenderPipeline::VolumeManager volume_manager;
        bool overlay_enabled = false;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        Rhi::BarrierMode barrier_mode = Rhi::BarrierMode::Legacy;
        std::optional<RenderPipeline::TextureUploader> textures;
        std::optional<RenderPipeline::ModelUploader> uploader;
        std::optional<ModelLibrary> library;
        // Animator が引くレストの姿勢とクリップ。
        std::optional<AnimationLibrary> animation_library;
        // Collider の Material の値を引く。ファイルの変更は見ない。
        std::optional<PhysicsMaterialLibrary> physics_materials;
        std::optional<PhysicsMeshLibrary> physics_meshes;
        std::unique_ptr<RenderPipeline::DeferredRenderer> deferred;
        std::unique_ptr<RenderPipeline::MaterialCache> material_cache;
        // 粒用の材質の表。画像を material_cache から引くので、すぐ後ろに宣言して、先に壊す。
        std::unique_ptr<RenderPipeline::ParticleMaterialCache> particle_materials;
        UnusedAssetRelease unused_assets;
        // 裏で読むシーンのアセット。2 つの材質の表を指すので、そのあとに宣言して、先に壊す。
        std::optional<SceneAssetLoader> asset_loader;
        // エディタ用の表示の選択マスクと ID バッファを描く（Editor Overlay のときだけ）。
        std::unique_ptr<RenderPipeline::EditorMeshRenderer> renderer;
        std::unique_ptr<RenderPipeline::EditorOverlay> overlay;
        // UI の枠とつまみを、ImGui のフレームに足すもの（ui_handles のときだけ作る）。
        std::unique_ptr<RenderPipeline::IImGuiClient> ui_handles_client;
        std::unique_ptr<Rhi::Texture> target;
        std::unique_ptr<Rhi::Texture> depth;
        std::unique_ptr<Rhi::ReadbackBuffer> readback;
        std::unique_ptr<RenderGraph::TransientResourcePool> pool;
        std::unique_ptr<RenderGraph::GpuTimer> timer;
        Rhi::GpuMarkers markers;
        std::optional<RenderGraph::PassTimingAverager> averager;
        // このビューの履歴。アップスケールでは出力の大きさ、それ以外では SSR が拾う前のフレームの色。
        // 最後の WaitIdle まで生きる。
        RenderPipeline::TemporalHistory view_history;
        RenderGraph::RenderGraph graph;
        bool is_playing = false;
        // --animation-time と --frames 2 以上: 1 フレーム目は姿勢のまま止め、2 フレーム目から Play で進める。
        bool play_after_pose = false;
        std::unique_ptr<Rhi::ReadbackBuffer> motion_readback;
        // --report-exposure: 最後のフレームの Scene Color と露出のバッファを読み戻す。
        std::unique_ptr<Rhi::ReadbackBuffer> exposure_color_readback;
        std::unique_ptr<Rhi::ReadbackBuffer> exposure_state_readback;
        // --indirect-diffuse-frames: 同じ読み戻しで、最後の N フレームの露出前の線形の色を集める。
        std::vector<std::vector<float>> linear_frames;
        // --day-length と --fixed-delta: 時刻をフレーム番号から数え直す。
        bool counts_time_of_day = false;
        std::vector<float> day_start_times;
        // Time Of Day を持つエンティティの置き場。フレームごとに集め直すので、確保を使い回す。
        std::vector<Scene::Entity> clocks;
        // --frame-stats: フレームごとに Final の入力を数える。
        std::unique_ptr<RenderPipeline::FrameStatistics> frame_statistics;
        std::unique_ptr<Rhi::RootSignature> statistics_root;
        std::optional<Scene::Entity> demo_character;
        std::vector<Quaternion> first_bone_rotations;
    };
}

#include "Runtime/TestScenes/EcsSceneRun.h"

#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>

#include "Asset/PrefabExpander.h"
#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/DemoRunStats.h"
#include "Runtime/HeadlessAssetScan.h"
#include "Runtime/ScriptTimeOfDayFields.h"
#include "Scene/Animator.h"
#include "Scene/BuildSceneSettings.h"
#include "Scene/AnimatorSystem.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/PhysicsSettings.h"
#include "Scene/SceneLoader.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemSchedule.h"
#include "Scene/TransformSystem.h"
#include "Scene/UI/UiFonts.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // --frame-stats でボーンの変化を測るエンティティ。ClipKeyInput を持つ Animator、無ければ最初の Animator。
        std::optional<Scene::Entity> FindDemoCharacter(Scene::Scene& scene)
        {
            std::optional<Scene::Entity> found;
            // ClipKeyInput はプロジェクトのスクリプトの型なので、C++ の型ではなく名前で引く。
            std::vector<Scene::Entity> key_input_entities;
            Scene::CollectWithComponent(scene, "ClipKeyInput", key_input_entities);
            for (const Scene::Entity& entity : key_input_entities)
            {
                if (entity.Has<Scene::Animator>())
                {
                    found = entity;
                    break;
                }
            }
            if (!found)
            {
                scene.ForEach<Scene::Animator>([&found](Scene::Entity entity) {
                    if (!found)
                    {
                        found = entity;
                    }
                });
            }
            return found;
        }
    }

    EcsSceneRun::EcsSceneRun(Rhi::Device& device, const TestSceneRequest& request, const EcsSceneOptions& options)
        : device(device), request(request), options(options), width(request.width != 0 ? request.width : options.width),
          height(request.height != 0 ? request.height : options.height),
          upscaling(request.render_scale && RenderPipeline::IsUpscaling(*request.render_scale)),
          internal_size(this->upscaling ? RenderPipeline::ComputeInternalResolution({this->width, this->height},
                                                                                    *request.render_scale)
                                        : RenderPipeline::Uint2{this->width, this->height}),
          extract(GetRenderExtractContext())
    {
    }

    EcsSceneRun::~EcsSceneRun()
    {
        // asset_loader は scene_manager より先に壊れる。
        this->scene_manager.SetAssetPreloader(nullptr);
        // 呼び出し元に残さないよう、どの終わり方でも外す。途中の段で失敗して終わるときも、ここを通る。
        this->extract.models = nullptr;
        this->extract.fonts = nullptr;
        Scene::SetUiFonts(nullptr);
        Scene::SetUiContentProvider(nullptr);
        // 控えを、次のシーンに残さない。
        this->extract.text_cache = {};
        Scene::SetAnimationProvider(nullptr);
        Scene::SetAudioClipProvider(nullptr);
        this->extract.selection.clear();
        this->extract.scene = {};
    }

    Result<void> EcsSceneRun::Load()
    {
        const std::filesystem::path data_directory = FindTestDataDirectory();
        const std::filesystem::path scene_path =
            this->request.scene_file
                ? *this->request.scene_file
                : data_directory.parent_path() / "Scenes" / std::filesystem::path(this->options.scene_file);
        std::ifstream scene_stream(scene_path, std::ios::binary);
        if (!scene_stream)
        {
            LogError(std::format("シーンのファイルを開けない: {}", ToUtf8(scene_path.wstring())));
            return std::unexpected(E_FAIL);
        }
        const std::string scene_text((std::istreambuf_iterator<char>(scene_stream)), std::istreambuf_iterator<char>());

        // GUID の表（Sponza の .meta）と、シーンの ECS。表のパスは project_root からの相対。
        // 走査のフォルダ: --project-dir があれば <根>/Assets、無ければシーンごとの既定。どちらも --asset-root
        // （根の中のものだけ）を足す。
        const HeadlessAssetScan asset_scan =
            ResolveHeadlessAssetScan({.project_dir = this->request.project_dir,
                                      .data_directory = data_directory,
                                      .repo_asset_folder = this->options.repo_asset_folder,
                                      .extra_repo_asset_folder = this->options.extra_repo_asset_folder,
                                      .asset_folder = this->options.asset_folder,
                                      .asset_roots = this->request.asset_roots});
        this->project_root = asset_scan.root;
        this->repo_root =
            this->request.project_dir ? *this->request.project_dir : data_directory.parent_path().parent_path();
        for (const std::filesystem::path& root : asset_scan.ignored_roots)
        {
            LogWarning(std::format("--asset-root が{}の外（無視する）: {}",
                                   this->request.project_dir ? "プロジェクト" : "テストデータ", root.generic_string()));
        }
        if (!asset_scan.folders.empty())
        {
            this->registry.Scan(this->project_root, asset_scan.folders);
        }
        this->prefab_source = Asset::MakePrefabTextSource(this->registry, this->project_root);
        const Asset::PrefabTextSource& prefabs = this->prefab_source;
        // スクリプトの DLL は、シーンごとの走査先に関係なく、起動のときにリポジトリの根から読む。そのため、
        // スクリプトの .h の GUID も、シーンごとの表に無ければ、同じ根のスクリプトのフォルダから引く。
        // テストデータだけを走査するシーンでも、プロジェクトのスクリプトのコンポーネントを読めるようにする。
        this->script_registry.Scan(this->repo_root,
                                   this->request.project_dir ? "Assets/Scripts" : "Samples/Demo/Assets/Scripts");
        const Asset::ScriptTypeSource scene_scripts = Asset::MakeScriptTypeSource(this->registry);
        const Asset::ScriptTypeSource project_scripts = Asset::MakeScriptTypeSource(this->script_registry);
        // 2 つの引く関数は、値で捕まえる。この関数は、Load のあとも、シーンの切り替えで呼ばれるため。
        this->script_source = [scene_scripts, project_scripts](std::string_view guid_text) {
            auto type_name = scene_scripts(guid_text);
            return type_name ? type_name : project_scripts(guid_text);
        };
        const Asset::ScriptTypeSource& scripts = this->script_source;
        if (const auto loaded = Scene::LoadSceneYaml(this->scene, scene_text, prefabs, scripts); !loaded)
        {
            LogError(
                std::format("シーンのファイルを読めない（{} 行目）: {}", loaded.error().line, loaded.error().message));
            return std::unexpected(E_FAIL);
        }
        if (this->request.fixed_time_of_day)
        {
            Scene::SetFixedFloatField(this->scene, TimeOfDayFields::COMPONENT, TimeOfDayFields::TIME,
                                      *this->request.fixed_time_of_day);
        }
        const auto schedule = Scene::BuildSchedule(Scene::SystemRegistry::Get().GetSystems());
        if (!schedule)
        {
            LogError(std::format("システムの順番を決められない: {}", schedule.error().message));
            return std::unexpected(E_FAIL);
        }
        this->system_runner.emplace(*schedule);
        this->system_runner->SetPhysicsSettings(Scene::LoadPhysicsSettings(this->project_root));
        {
            // スクリプトの GUID を引くフォルダと同じ根から、一覧とシーンを引く。
            const std::filesystem::path switch_root =
                std::filesystem::absolute(this->request.project_dir ? std::filesystem::path(*this->request.project_dir)
                                                                    : this->repo_root / "Samples" / "Demo");
            const std::filesystem::path relative = std::filesystem::absolute(scene_path)
                                                       .lexically_normal()
                                                       .lexically_relative(switch_root.lexically_normal());
            // 根の外のシーンは、一覧のパスで表せないので、空にする。
            const bool is_inside = !relative.empty() && *relative.begin() != "..";
            this->ConnectSceneManager(switch_root, is_inside ? ToUtf8(relative.generic_wstring()) : std::string());
        }
        this->extract.volume_profiles = nullptr;
        if (!this->options.volume_profile.empty())
        {
            auto profile = RenderPipeline::LoadVolumeProfile(this->repo_root /
                                                             std::filesystem::path(this->options.volume_profile));
            if (!profile)
            {
                LogError(std::format("Volume Profile を読めない（{} 行目）: {}", profile.error().line,
                                     profile.error().message));
                return std::unexpected(E_FAIL);
            }
            // Volume の m_Profile はパスか GUID（エディタで保存したシーンは GUID）。表にあれば GUID でも引く。
            const std::optional<Asset::AssetGuid> guid = this->registry.FindGuid(this->options.volume_profile);
            // extract はこの関数より長く残るので、Profile は関数に持たせる。
            this->extract.volume_profiles = [reference = std::string(this->options.volume_profile),
                                             guid_text = guid ? guid->ToString() : std::string(),
                                             loaded = std::make_shared<const RenderPipeline::VolumeProfile>(
                                                 std::move(*profile))](std::string_view asked) {
                return asked == reference || (!guid_text.empty() && asked == guid_text) ? loaded.get() : nullptr;
            };
        }
        // 環境光は、環境光の設定が ECS に入るまでの仮の値（基準の画像を作ったときの値）。
        this->extract.scene.ambient = this->options.ambient;
        // --volume-profile があれば、シーンごとの既定の代わりに、その Profile
        // を敷く（相対ならリポジトリの根から）。
        if (this->request.volume_profile || !this->options.default_volume_profile.empty())
        {
            const std::filesystem::path profile_path =
                this->request.volume_profile
                    ? this->repo_root / *this->request.volume_profile
                    : (this->options.default_volume_profile_from_repo ? this->repo_root
                                                                      : data_directory / "VolumeProfile") /
                          std::filesystem::path(this->options.default_volume_profile);
            auto loaded = RenderPipeline::LoadVolumeProfile(profile_path, &this->registry);
            if (!loaded)
            {
                LogError(std::format("Volume Profile を読めない（{} 行目）: {}", loaded.error().line,
                                     loaded.error().message));
                return std::unexpected(E_FAIL);
            }
            this->volume_profile.emplace(std::move(*loaded));
            this->volume_manager.SetDefaultProfile(&*this->volume_profile);
        }
        this->extract.scene.uniform_environment = this->options.uniform_environment;
        // エディタ用の表示。選択アウトラインを描くエンティティは、引数があればそれ、無ければ既定。
        this->overlay_enabled = this->request.editor_overlay || this->options.always_editor_overlay;
        this->extract.selection.clear();
        if (this->overlay_enabled)
        {
            if (!this->request.selection.empty())
            {
                this->extract.selection = this->request.selection;
            }
            else
            {
                for (const std::string_view text : this->options.default_selections)
                {
                    if (const auto guid = Guid::Parse(text))
                    {
                        this->extract.selection.push_back(*guid);
                    }
                }
            }
        }
        return {};
    }

    void EcsSceneRun::ConnectSceneManager(const std::filesystem::path& root, std::string start_scene)
    {
        (void)Scene::BuildSceneListReloader::Load(root, this->build_scenes);
        this->scene_manager.SetSources({.scenes = Scene::MakeSceneTextSource(root),
                                        .prefabs = this->prefab_source,
                                        .scripts = this->script_source,
                                        .make_read_sources = [this, root]() { return this->MakeReadSources(root); },
                                        .build_scenes = &this->build_scenes});
        this->scene_manager.SetStartScene(std::move(start_scene));
        this->system_runner->SetSceneManager(&this->scene_manager);
    }

    Scene::SceneReadSources EcsSceneRun::MakeReadSources(const std::filesystem::path& root) const
    {
        // ワーカーには、表の写しを渡す。引く順は、script_source と同じ。
        const auto assets = std::make_shared<const Asset::AssetRegistry>(this->registry);
        const auto script_assets = std::make_shared<const Asset::AssetRegistry>(this->script_registry);
        Scene::SceneReadSources read;
        read.scenes = Scene::MakeSceneTextSource(root);
        read.prefabs = [assets, inner = Asset::MakePrefabTextSource(*assets, this->project_root)](
                           std::string_view guid) { return inner(guid); };
        read.scripts = [assets, script_assets, scene_scripts = Asset::MakeScriptTypeSource(*assets),
                        project_scripts = Asset::MakeScriptTypeSource(*script_assets)](std::string_view guid) {
            auto type_name = scene_scripts(guid);
            return type_name ? type_name : project_scripts(guid);
        };
        return read;
    }

    void EcsSceneRun::ResetSwitchedState()
    {
        // --day-length の値は、最初のシーンのエンティティに書いたので、エンティティと一緒に消えている。
        // 残すと、次のフレームに day_start_times の範囲の外を読むことがある。
        this->counts_time_of_day = false;
        this->day_start_times.clear();
        this->clocks.clear();
        if (this->demo_character.has_value())
        {
            this->demo_character = FindDemoCharacter(this->scene);
        }
        this->first_bone_rotations.clear();
    }

    Result<void> EcsSceneRun::PrepareFrames()
    {
        // --animation-time: 全 Animator をこの秒の姿勢にして、時間を進めない（--play が無ければ Stopped で回す）。
        if (this->request.animation_time)
        {
            Scene::ApplyAnimatorPoses(this->scene, *this->request.animation_time);
        }
        this->is_playing = !this->options.is_stopped && (this->request.play || !this->request.animation_time);
        // --animation-time と --frames 2 以上: 1 フレーム目は姿勢のまま止め、2 フレーム目から Play で進める
        // （「その秒」と「1 フレーム後」を並べて撮る）。
        this->play_after_pose = this->request.animation_time && this->request.frame_count >= 2;
        // --day-length と --fixed-delta: 時刻をフレーム番号から数え直す。フレーム 0 は始めの時刻（経過時間 0）、
        // フレーム k は始めから k 回進めた時刻。float を毎フレーム足すと誤差が溜まり、1 日の終わりで 0 に戻る。
        this->counts_time_of_day = this->request.day_length > 0.0f && this->request.fixed_delta.has_value();
        if (this->request.day_length > 0.0f)
        {
            Scene::CollectWithComponent(this->scene, TimeOfDayFields::COMPONENT, this->clocks);
            for (const Scene::Entity& clock : this->clocks)
            {
                Scene::WriteFloatField(clock, TimeOfDayFields::COMPONENT, TimeOfDayFields::DAY_LENGTH,
                                       this->request.day_length);
                this->day_start_times.push_back(
                    Scene::ReadFloatField(clock, TimeOfDayFields::COMPONENT, TimeOfDayFields::TIME).value_or(0.0f));
            }
        }
        // --frame-stats: フレームごとに Final の入力を数え、GPU の完了を待って読む。記録は先に確保する。
        if (this->request.demo_run_stats != nullptr)
        {
            auto root = Report(Rhi::RootSignature::Create(this->device), "ルートシグネチャを作れない");
            if (!root)
            {
                return std::unexpected(root.error());
            }
            this->statistics_root = std::move(*root);
            auto statistics =
                Report(RenderPipeline::FrameStatistics::Create(this->device, *this->heap, *this->statistics_root),
                       "フレームの統計を作れない");
            if (!statistics)
            {
                return std::unexpected(statistics.error());
            }
            this->frame_statistics = std::move(*statistics);
            this->request.demo_run_stats->frames.clear();
            this->request.demo_run_stats->frames.reserve(this->request.frame_count);
            this->demo_character = FindDemoCharacter(this->scene);
            // Humanoid のボーンは 55 個まで。余裕を持って確保する。
            this->first_bone_rotations.reserve(128);
        }
        // Transform System より前に動くシステム（Orbit
        // Camera）が、最初のフレームでもワールドの行列を読めるようにする。
        Scene::UpdateTransforms(this->scene);
        if (!this->options.play_events.empty())
        {
            // マウスの当たり判定は、前のフレームの配置を使う。イベントを入れる前に 1 フレーム回して、配置を作る。
            this->play_input.play_state = Scene::PlayState::Playing;
            this->scene.SetUiScreenSize(Scene::UiScreenSize{this->width, this->height});
            this->system_runner->Run(this->scene, Scene::FrameAdvance{.run_play_only = true}, 0.0f, &this->play_input);
        }
        return {};
    }
}

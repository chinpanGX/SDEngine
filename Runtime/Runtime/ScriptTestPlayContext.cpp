#include "Runtime/ScriptTestPlayContext.h"

#include <array>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>

#include "Asset/PrefabExpander.h"
#include "Core/TaskScheduler.h"
#include "Core/TextBoundary.h"
#include "Scene/BuildSceneSettings.h"
#include "Scene/InputAxisSettings.h"
#include "Scene/PhysicsSettings.h"
#include "Scene/PlayController.h"
#include "Scene/PlayState.h"
#include "Scene/TransformSystem.h"

namespace SDEngine
{
    namespace
    {
        void Send(Scene::PlayInput& play_input, const InputEvent& event)
        {
            play_input.collector.Collect(std::span<const InputEvent>(&event, 1));
        }

        // マウスのボタンのキーなら、ボタンの番号（0 が左、1 が右、2 が中）。
        std::optional<int32_t> ToMouseButtonIndex(Scene::KeyCode key)
        {
            switch (key)
            {
            case Scene::KeyCode::Mouse0:
                return 0;
            case Scene::KeyCode::Mouse1:
                return 1;
            case Scene::KeyCode::Mouse2:
                return 2;
            default:
                return std::nullopt;
            }
        }
    }

    RuntimePlayContext::RuntimePlayContext(std::filesystem::path project_directory,
                                           const Scene::SystemSchedule& schedule,
                                           const Asset::PrefabTextSource& prefabs,
                                           const Asset::ScriptTypeSource& scripts, const Asset::AssetRegistry* registry)
        : project_directory(std::move(project_directory)), prefabs(prefabs), scripts(scripts), runner(schedule)
    {
        this->play_input.play_state = Scene::PlayState::Playing;
        this->play_input.read_clipboard = [this]() { return this->clipboard; };
        this->play_input.write_clipboard = [this](std::string_view text) { this->clipboard = text; };
        this->play_input.axis_settings = Scene::LoadInputAxisSettings(this->project_directory);
        this->runner.SetPhysicsSettings(Scene::LoadPhysicsSettings(this->project_directory));
        (void)Scene::BuildSceneListReloader::Load(this->project_directory, this->build_scenes);
        std::function<Scene::SceneReadSources()> make_read_sources;
        if (registry != nullptr)
        {
            // ワーカーには、表の写しを渡す。表は、ここで 1 回だけ写す。テストのあいだ、表は変わらないため。
            const auto copy = std::make_shared<const Asset::AssetRegistry>(*registry);
            make_read_sources = [copy, root = this->project_directory]() {
                Scene::SceneReadSources read;
                read.scenes = Scene::MakeSceneTextSource(root);
                read.prefabs = [copy, inner = Asset::MakePrefabTextSource(*copy, root)](std::string_view guid) {
                    return inner(guid);
                };
                read.scripts = [copy, inner = Asset::MakeScriptTypeSource(*copy)](std::string_view guid) {
                    return inner(guid);
                };
                return read;
            };
        }
        // 読む元は写して渡す。SceneManager が、関数を値で持つため。
        this->scene_manager.SetSources({.scenes = Scene::MakeSceneTextSource(this->project_directory),
                                        .prefabs = this->prefabs,
                                        .scripts = this->scripts,
                                        .make_read_sources = std::move(make_read_sources),
                                        .build_scenes = &this->build_scenes});
        this->runner.SetSceneManager(&this->scene_manager);
        // フォーカスが無いと、入力はいつも空になる。
        Send(this->play_input, {.type = InputEventType::FocusGained});
        // 最初の MouseMove は基準になるだけで、移動量に入らない。先に渡して、最初の MoveMouse から移動量に入れる。
        Send(this->play_input, {.type = InputEventType::MouseMove, .x = 0.0f, .y = 0.0f});
    }

    Result<void, Scene::SceneLoadError> RuntimePlayContext::LoadScene(std::string_view path)
    {
        auto loaded = Testing::LoadSceneFile(this->scene, this->project_directory, path, this->prefabs, this->scripts);
        if (loaded)
        {
            // エディタでは、再生の前からワールドの行列がある。そろえないと、行列を作るシステムより前に動く
            // システムが、最初のフレームで単位行列を読む。
            Scene::UpdateTransforms(this->scene);
            this->scene_manager.SetStartScene(std::string(path));
        }
        return loaded;
    }

    void RuntimePlayContext::Step(uint32_t frame_count)
    {
        for (uint32_t index = 0; index < frame_count; ++index)
        {
            TaskScheduler::GetCurrent().BeginFrame();
            // 経過時間を渡さない Run は実時間を測るので、結果が毎回変わる。
            this->runner.Run(this->scene, Scene::FrameAdvance{.run_play_only = true}, Scene::STEP_DELTA_SECONDS,
                             &this->play_input);
            this->scene.FlushEntityCommands(this->prefabs, this->scripts);
            ++this->stepped_frames;
        }
    }

    Scene::Scene& RuntimePlayContext::GetScene()
    {
        return this->scene;
    }

    void RuntimePlayContext::PressKey(Scene::KeyCode key, std::source_location location)
    {
        this->SendKey("PressKey", key, InputEventType::KeyDown, InputEventType::MouseDown, location);
    }

    void RuntimePlayContext::ReleaseKey(Scene::KeyCode key, std::source_location location)
    {
        this->SendKey("ReleaseKey", key, InputEventType::KeyUp, InputEventType::MouseUp, location);
    }

    void RuntimePlayContext::PressMouseButton(int32_t button, std::source_location location)
    {
        this->SendMouseButton("PressMouseButton", button, InputEventType::MouseDown, location);
    }

    void RuntimePlayContext::ReleaseMouseButton(int32_t button, std::source_location location)
    {
        this->SendMouseButton("ReleaseMouseButton", button, InputEventType::MouseUp, location);
    }

    void RuntimePlayContext::MoveMouse(int32_t dx, int32_t dy)
    {
        this->fake_mouse_position.x += dx;
        this->fake_mouse_position.y += dy;
        Send(this->play_input, {.type = InputEventType::MouseMove,
                                .x = static_cast<float>(this->fake_mouse_position.x),
                                .y = static_cast<float>(this->fake_mouse_position.y)});
    }

    void RuntimePlayContext::ScrollWheel(float steps)
    {
        Send(this->play_input, {.type = InputEventType::MouseWheel, .wheel = steps});
    }

    void RuntimePlayContext::TypeText(std::string_view text)
    {
        // 窓は、文字を 1 字ずつ渡す。同じ形にするため、Unicode の 1 文字ごとに分ける。
        const auto size = static_cast<uint32_t>(text.size());
        uint32_t offset = 0;
        while (offset < size)
        {
            const uint32_t end = FindCodePointEnd(text, offset);
            Send(this->play_input,
                 {.type = InputEventType::Text, .text = std::string(text.substr(offset, end - offset))});
            offset = end;
        }
    }

    void RuntimePlayContext::SetComposition(std::string_view text, uint32_t target_begin, uint32_t target_end)
    {
        // 番号は、今の頼みに合わせる。古い番号の変換中の文字は、PlayInputSystem が捨てるため。
        Send(this->play_input, {.type = InputEventType::Composition,
                                .text = std::string(text),
                                .composition_cursor = static_cast<uint32_t>(text.size()),
                                .composition_target_begin = target_begin,
                                .composition_target_end = target_end,
                                .generation = this->play_input.text_input_request.generation});
    }

    void RuntimePlayContext::SendKey(std::string_view function, Scene::KeyCode key, InputEventType key_type,
                                     InputEventType button_type, const std::source_location& location)
    {
        // 再生中のマウスのボタンは、キーではなくボタンの入力で届く。キーで渡すと、右ボタンの欄が真にならない。
        if (const std::optional<int32_t> button = ToMouseButtonIndex(key))
        {
            this->SendMouseButton(function, *button, button_type, location);
            return;
        }
        // 0（キーなし）をそのまま渡すと 0 番のキーが押された状態になり、ゲームパッドのボタンは仮想キーコードが無い。
        const int32_t virtual_key = Scene::ToVirtualKey(key);
        if (virtual_key <= 0)
        {
            Testing::RecordTestFailure(
                location.file_name(), location.line(),
                std::format("{}: 入れられないキー（KeyCode の値 {}）", function, static_cast<int32_t>(key)));
            return;
        }
        Send(this->play_input, {.type = key_type, .key = virtual_key});
    }

    void RuntimePlayContext::SendMouseButton(std::string_view function, int32_t button, InputEventType type,
                                             const std::source_location& location)
    {
        constexpr std::array BUTTONS = {MouseButton::Left, MouseButton::Right, MouseButton::Middle};
        if (button < 0 || button >= static_cast<int32_t>(BUTTONS.size()))
        {
            Testing::RecordTestFailure(location.file_name(), location.line(),
                                       std::format("{}: 入れられないボタン（{}）", function, button));
            return;
        }
        Send(this->play_input, {.type = type, .button = BUTTONS[static_cast<size_t>(button)]});
    }

    uint32_t RuntimePlayContext::GetFrameCount() const
    {
        return this->stepped_frames;
    }
}

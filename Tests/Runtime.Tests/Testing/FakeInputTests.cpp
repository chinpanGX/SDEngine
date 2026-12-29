// テストのマクロは、この印が無いとコンパイルエラーになる。
#define SDENGINE_TEST_ASSEMBLY
#include "Scene/ScriptTest.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestFiles.h"
#include "Common/TestGuid.h"
#include "Core/FrameTiming.h"
#include "Runtime/ScriptTestRunner.h"
#include "Scene/EntityInfo.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SceneWriter.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"

namespace
{
    using SDEngine::Scene::Input;
    using SDEngine::Scene::KeyCode;
    using SDEngine::Scene::PlayInput;

    // RunFakeInputTest のあいだだけ、写す先を指す。ほかのテストがこのシステムを回しても、何も確保しない。
    std::vector<PlayInput>* recorded_frames = nullptr;

    // FakeInputRejected の、1 つ目の呼び出しの行。
    uint32_t first_rejected_line = 0;

    struct FakeInputRun
    {
        // 実行した全テストの、フレームごとの PlayInput（実行した順）。
        std::vector<PlayInput> frames;
        std::vector<SDEngine::ScriptTestResult> results;
    };

    struct FakeInputRecorderSystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            if (recorded_frames != nullptr && context.play_input != nullptr)
            {
                recorded_frames->push_back(*context.play_input);
            }
        }
    };

    // 既定の軸に無い名前にする（設定を読まない実装で落ちるように）。
    constexpr std::string_view INPUT_MANAGER = "--- !u!13 &1\n"
                                               "InputManager:\n"
                                               "  m_Axes:\n"
                                               "  - serializedVersion: 3\n"
                                               "    m_Name: TestMove\n"
                                               "    negativeButton: j\n"
                                               "    positiveButton: k\n"
                                               "    altNegativeButton: \n"
                                               "    altPositiveButton: \n"
                                               "    gravity: 3\n"
                                               "    dead: 0.001\n"
                                               "    sensitivity: 3\n"
                                               "    snap: 0\n"
                                               "    invert: 0\n"
                                               "    type: 0\n"
                                               "    axis: 0\n"
                                               "    joyNum: 0\n";

    void WriteFile(const std::filesystem::path& file, std::string_view text)
    {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }

    // 一時プロジェクトにシーンと入力の設定を置き、pattern に合う PlayMode のテストを、1 回の RunScriptTests で
    // 続けて実行する（順は名前の順）。
    // SDEngine::TaskScheduler は作らない。RunScriptTests がテストごとに作る。
    FakeInputRun RunFakeInputTest(std::string_view pattern)
    {
        const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();

        SDEngine::Scene::Scene scene;
        const auto entity = scene.CreateEntity(SDEngine::Tests::TestGuid(1));
        REQUIRE(entity.has_value());
        entity->Add(SDEngine::Scene::EntityInfo{.name = "target"});
        entity->Add(SDEngine::Scene::Transform{});
        const auto scene_text = SDEngine::Scene::WriteSceneYaml(scene);
        REQUIRE(scene_text.has_value());
        WriteFile(root / "Assets/Scenes/FakeInput.scene", *scene_text);
        WriteFile(root / "Assets/Settings/InputManager.asset", INPUT_MANAGER);

        FakeInputRun run;
        recorded_frames = &run.frames;
        auto results = SDEngine::RunScriptTests({.project_directory = root,
                                                 .filter = std::format(R"(.*\.{}$)", pattern),
                                                 .mode = SDEngine::ScriptTestMode::Play});
        recorded_frames = nullptr;
        std::error_code error;
        std::filesystem::remove_all(root, error);
        REQUIRE(results.has_value());
        run.results = std::move(*results);
        return run;
    }
}

SDENGINE_SYSTEM(FakeInputRecorderSystem, SDEngine::FrameTiming::Initialization, .after = {"PlayInputSystem"})

SDENGINE_PLAY_TEST(FakeInputKey, "Assets/Scenes/FakeInput.scene")
{
    ctx.PressKey(KeyCode::A);
    ctx.Step(2);
    ctx.ReleaseKey(KeyCode::A);
    ctx.Step(2);
}

SDENGINE_PLAY_TEST(FakeInputText, "Assets/Scenes/FakeInput.scene")
{
    ctx.TypeText("a𠮷");
    ctx.Step(1);
    ctx.SetComposition("にほん", 0, 9);
    ctx.Step(1);
    ctx.SetComposition("");
    ctx.Step(1);
}

SDENGINE_PLAY_TEST(FakeInputShift, "Assets/Scenes/FakeInput.scene")
{
    ctx.PressKey(KeyCode::LeftShift);
    ctx.Step(1);
}

SDENGINE_PLAY_TEST(FakeInputKeyLeftHeld, "Assets/Scenes/FakeInput.scene")
{
    ctx.PressKey(KeyCode::A);
    ctx.Step(1);
}

SDENGINE_PLAY_TEST(FakeInputNothing, "Assets/Scenes/FakeInput.scene")
{
    ctx.Step(1);
}

SDENGINE_PLAY_TEST(FakeInputAxis, "Assets/Scenes/FakeInput.scene")
{
    ctx.Step(1);
    ctx.PressKey(KeyCode::K);
    ctx.Step(2);
}

SDENGINE_PLAY_TEST(FakeInputMouseMove, "Assets/Scenes/FakeInput.scene")
{
    ctx.MoveMouse(5, 0);
    ctx.Step(2);
    ctx.MoveMouse(5, 0);
    ctx.MoveMouse(5, -2);
    ctx.Step(2);
}

SDENGINE_PLAY_TEST(FakeInputMouseButton, "Assets/Scenes/FakeInput.scene")
{
    for (int32_t button = 0; button < 3; ++button)
    {
        ctx.PressMouseButton(button);
        ctx.Step(2);
        ctx.ReleaseMouseButton(button);
        ctx.Step(1);
    }
}

SDENGINE_PLAY_TEST(FakeInputMouseKeyCode, "Assets/Scenes/FakeInput.scene")
{
    ctx.PressKey(KeyCode::Mouse1);
    ctx.Step(1);
    ctx.ReleaseKey(KeyCode::Mouse1);
    ctx.Step(1);
}

SDENGINE_PLAY_TEST(FakeInputWheel, "Assets/Scenes/FakeInput.scene")
{
    ctx.ScrollWheel(2.0f);
    ctx.Step(2);
    ctx.ScrollWheel(-1.0f);
    ctx.Step(1);
}

SDENGINE_PLAY_TEST(FakeInputRejected, "Assets/Scenes/FakeInput.scene")
{
    first_rejected_line = __LINE__ + 1;
    ctx.PressKey(KeyCode::None);
    ctx.ReleaseKey(KeyCode::None);
    ctx.PressKey(KeyCode::JoystickButton0);
    ctx.ReleaseKey(KeyCode::JoystickButton0);
    ctx.PressMouseButton(-1);
    ctx.ReleaseMouseButton(-1);
    ctx.PressMouseButton(3);
    ctx.ReleaseMouseButton(3);
    ctx.Step(1);
}

TEST_SUITE("FakeInput")
{
    // 受け入れ条件 1
    TEST_CASE("a pressed key is down for one frame, held until released, and up for one frame")
    {
        const auto frames = RunFakeInputTest("FakeInputKey").frames;
        REQUIRE(frames.size() == 4);
        constexpr std::array<bool, 4> DOWN = {true, false, false, false};
        constexpr std::array<bool, 4> HELD = {true, true, false, false};
        constexpr std::array<bool, 4> UP = {false, false, true, false};
        for (size_t i = 0; i < frames.size(); ++i)
        {
            CAPTURE(i);
            const Input input(&frames[i]);
            CHECK(input.GetKeyDown(KeyCode::A) == DOWN[i]);
            CHECK(input.GetKey(KeyCode::A) == HELD[i]);
            CHECK(input.GetKeyUp(KeyCode::A) == UP[i]);
            CHECK_FALSE(input.GetKey(KeyCode::B));
        }
    }

    TEST_CASE("fake text and composition reach the play input")
    {
        const auto frames = RunFakeInputTest("FakeInputText").frames;
        REQUIRE(frames.size() == 3);
        // 文字は、1 字が 1 件。
        REQUIRE(frames[0].text_events.size() == 2);
        CHECK(frames[0].text_events[0].type == SDEngine::InputEventType::Text);
        CHECK(frames[0].text_events[0].text == "a");
        CHECK(frames[0].text_events[1].type == SDEngine::InputEventType::Text);
        CHECK(frames[0].text_events[1].text == "𠮷");
        REQUIRE(frames[1].text_events.size() == 1);
        CHECK(frames[1].text_events[0].type == SDEngine::InputEventType::Composition);
        CHECK(frames[1].text_events[0].text == "にほん");
        CHECK(frames[1].text_events[0].composition_target_begin == 0);
        CHECK(frames[1].text_events[0].composition_target_end == 9);
        CHECK(frames[1].text_events[0].composition_cursor == 9);
        REQUIRE(frames[2].text_events.size() == 1);
        CHECK(frames[2].text_events[0].type == SDEngine::InputEventType::Composition);
        CHECK(frames[2].text_events[0].text.empty());
    }

    TEST_CASE("a left modifier key is readable through Input")
    {
        const auto frames = RunFakeInputTest("FakeInputShift").frames;
        REQUIRE(frames.size() == 1);
        CHECK(Input(&frames[0]).GetKeyDown(KeyCode::LeftShift));
    }

    TEST_CASE("a key left held does not leak into the next test")
    {
        // 1 回の実行で続けて動かす。名前の順なので、KeyLeftHeld が先になる。
        const auto frames = RunFakeInputTest("FakeInput(KeyLeftHeld|Nothing)").frames;
        REQUIRE(frames.size() == 2);
        CHECK(Input(&frames[0]).GetKey(KeyCode::A));
        CHECK_FALSE(Input(&frames[1]).GetKey(KeyCode::A));
        CHECK_FALSE(Input(&frames[1]).GetKeyUp(KeyCode::A));
    }

    // 受け入れ条件 2。sensitivity 3 × 1/60 秒 = 0.05 ずつ増える。
    TEST_CASE("an axis of the project input settings moves while its positive key is held")
    {
        const auto frames = RunFakeInputTest("FakeInputAxis").frames;
        REQUIRE(frames.size() == 3);
        CHECK(Input(&frames[0]).GetAxis("TestMove") == 0.0f);
        CHECK(Input(&frames[1]).GetAxis("TestMove") == doctest::Approx(0.05f));
        CHECK(Input(&frames[2]).GetAxis("TestMove") == doctest::Approx(0.1f));
    }

    // 受け入れ条件 3
    TEST_CASE("mouse movement lasts one frame and adds up before a step")
    {
        const auto frames = RunFakeInputTest("FakeInputMouseMove").frames;
        REQUIRE(frames.size() == 4);
        constexpr std::array<std::array<int32_t, 2>, 4> DELTA = {{{5, 0}, {0, 0}, {10, -2}, {0, 0}}};
        constexpr std::array<std::array<float, 2>, 4> POSITION = {{{5, 0}, {5, 0}, {15, -2}, {15, -2}}};
        for (size_t i = 0; i < frames.size(); ++i)
        {
            CAPTURE(i);
            const Input input(&frames[i]);
            CHECK(input.GetMouseDelta().x == DELTA[i][0]);
            CHECK(input.GetMouseDelta().y == DELTA[i][1]);
            CHECK(input.GetMousePosition().x == POSITION[i][0]);
            CHECK(input.GetMousePosition().y == POSITION[i][1]);
        }
    }

    TEST_CASE("each mouse button is pressed, held and released on its own")
    {
        const auto frames = RunFakeInputTest("FakeInputMouseButton").frames;
        REQUIRE(frames.size() == 9);
        for (int32_t i = 0; i < 9; ++i)
        {
            // 1 つのボタンにつき 3 フレーム（押した、押したまま、離した）。
            const int32_t active = i / 3;
            const int32_t phase = i % 3;
            const PlayInput& frame = frames[static_cast<size_t>(i)];
            const Input input(&frame);
            for (int32_t button = 0; button < 3; ++button)
            {
                CAPTURE(i);
                CAPTURE(button);
                CHECK(input.GetMouseButtonDown(button) == (button == active && phase == 0));
                CHECK(input.GetMouseButton(button) == (button == active && phase != 2));
                CHECK(input.GetMouseButtonUp(button) == (button == active && phase == 2));
            }
            // Orbit Camera が読む欄。
            CHECK(frame.right_button == (active == 1 && phase != 2));
        }
    }

    TEST_CASE("a mouse button given as a key code is the same as the mouse button")
    {
        const auto frames = RunFakeInputTest("FakeInputMouseKeyCode").frames;
        REQUIRE(frames.size() == 2);
        CHECK(Input(&frames[0]).GetMouseButtonDown(1));
        CHECK(frames[0].right_button);
        CHECK(Input(&frames[1]).GetMouseButtonUp(1));
        CHECK_FALSE(frames[1].right_button);
    }

    TEST_CASE("the wheel lasts one frame and keeps its sign")
    {
        const auto frames = RunFakeInputTest("FakeInputWheel").frames;
        REQUIRE(frames.size() == 3);
        CHECK(Input(&frames[0]).GetMouseScrollDelta() == 2.0f);
        CHECK(Input(&frames[1]).GetMouseScrollDelta() == 0.0f);
        CHECK(Input(&frames[2]).GetMouseScrollDelta() == -1.0f);
    }

    // 受け入れ条件 4
    TEST_CASE("a key or button that cannot be faked fails the test at the calling line and adds no input")
    {
        const FakeInputRun run = RunFakeInputTest("FakeInputRejected");
        REQUIRE(run.results.size() == 1);
        CHECK_FALSE(run.results[0].passed);
        const auto& failures = run.results[0].failures;
        constexpr std::array<std::array<std::string_view, 2>, 8> EXPECTED = {{{"PressKey", "0"},
                                                                              {"ReleaseKey", "0"},
                                                                              {"PressKey", "256"},
                                                                              {"ReleaseKey", "256"},
                                                                              {"PressMouseButton", "-1"},
                                                                              {"ReleaseMouseButton", "-1"},
                                                                              {"PressMouseButton", "3"},
                                                                              {"ReleaseMouseButton", "3"}}};
        REQUIRE(failures.size() == EXPECTED.size());
        for (size_t i = 0; i < EXPECTED.size(); ++i)
        {
            CAPTURE(i);
            CHECK(failures[i].line == first_rejected_line + i);
            CHECK(failures[i].file.ends_with("FakeInputTests.cpp"));
            CHECK(failures[i].message.starts_with(EXPECTED[i][0]));
            CHECK(failures[i].message.find(EXPECTED[i][1]) != std::string::npos);
        }
        // 失敗のあとも、テストが続いて 1 フレーム進む。
        REQUIRE(run.frames.size() == 1);
        for (int32_t key = 0; key < 256; ++key)
        {
            CAPTURE(key);
            CHECK_FALSE(run.frames[0].down.Test(key));
            CHECK_FALSE(run.frames[0].pressed.Test(key));
            CHECK_FALSE(run.frames[0].released.Test(key));
        }
    }
}

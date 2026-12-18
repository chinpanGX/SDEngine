#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Asset/InputManagerFile.h"
#include "Common/TemporaryDirectory.h"
#include "Scene/InputAxisSettings.h"

namespace
{
    using SDEngine::Asset::InputAxis;
    using SDEngine::Asset::InputAxisType;

    // エディタ（InputManagerAssetSerializer）が書く形。空の文字列と空白を含む名前は引用符で囲まれる。
    constexpr std::string_view EDITED_ASSET = "%YAML 1.1\n"
                                              "%TAG !u! tag:unity3d.com,2011:\n"
                                              "--- !u!13 &1\n"
                                              "InputManager:\n"
                                              "  m_ObjectHideFlags: 0\n"
                                              "  serializedVersion: 2\n"
                                              "  m_Axes:\n"
                                              "  - serializedVersion: 3\n"
                                              "    m_Name: Steer\n"
                                              "    descriptiveName: \"\"\n"
                                              "    descriptiveNegativeName: \"\"\n"
                                              "    negativeButton: \"left shift\"\n"
                                              "    positiveButton: d\n"
                                              "    altNegativeButton: \"\"\n"
                                              "    altPositiveButton: \"joystick button 12\"\n"
                                              "    gravity: 2.5\n"
                                              "    dead: 0.19\n"
                                              "    sensitivity: 4\n"
                                              "    snap: 1\n"
                                              "    invert: 1\n"
                                              "    type: 2\n"
                                              "    axis: 3\n"
                                              "    joyNum: 2\n"
                                              "  - serializedVersion: 3\n"
                                              "    m_Name: Jump\n"
                                              "    descriptiveName: \n"
                                              "    descriptiveNegativeName: \n"
                                              "    negativeButton: \n"
                                              "    positiveButton: space\n"
                                              "    altNegativeButton: \n"
                                              "    altPositiveButton: \n"
                                              "    gravity: 1000\n"
                                              "    dead: 0.001\n"
                                              "    sensitivity: 1000\n"
                                              "    snap: 0\n"
                                              "    invert: 0\n"
                                              "    type: 0\n"
                                              "    axis: 0\n"
                                              "    joyNum: 0\n";

    InputAxis ExpectedSteer()
    {
        return InputAxis{.name = "Steer",
                         .negative_button = "left shift",
                         .positive_button = "d",
                         .alt_positive_button = "joystick button 12",
                         .gravity = 2.5f,
                         .dead = 0.19f,
                         .sensitivity = 4.0f,
                         .snap = true,
                         .invert = true,
                         .type = InputAxisType::JoystickAxis,
                         .axis = 3,
                         .joy_num = 2};
    }

    void WriteText(const std::filesystem::path& path, std::string_view text)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary);
        file << text;
    }
}

TEST_CASE("InputManagerFile default axes follow the spec table")
{
    const auto& axes = SDEngine::Asset::DefaultInputAxes();
    REQUIRE(axes.size() == 18);
    CHECK(axes[0] == InputAxis{.name = "Horizontal",
                               .negative_button = "left",
                               .positive_button = "right",
                               .alt_negative_button = "a",
                               .alt_positive_button = "d",
                               .gravity = 3.0f,
                               .dead = 0.001f,
                               .sensitivity = 3.0f,
                               .snap = true});
    CHECK(axes[6] == InputAxis{.name = "Mouse X", .sensitivity = 0.1f, .type = InputAxisType::MouseMovement});
    CHECK(axes[10] ==
          InputAxis{
              .name = "Vertical", .dead = 0.19f, .sensitivity = 1.0f, .type = InputAxisType::JoystickAxis, .axis = 3});
    CHECK(axes[17] == InputAxis{.name = "Cancel",
                                .positive_button = "escape",
                                .alt_positive_button = "joystick button 13",
                                .gravity = 1000.0f,
                                .dead = 0.001f,
                                .sensitivity = 1000.0f});
}

TEST_CASE("InputManagerFile reads the axes written in the asset")
{
    const auto loaded = SDEngine::Asset::LoadInputManager(EDITED_ASSET);
    REQUIRE(loaded);
    REQUIRE(loaded->size() == 2);
    CHECK((*loaded)[0] == ExpectedSteer());
    CHECK((*loaded)[1] == SDEngine::Asset::DefaultInputAxes()[5]);
}

TEST_CASE("InputManagerFile rejects files that are not the input settings")
{
    CHECK_FALSE(SDEngine::Asset::LoadInputManager("--- !u!114 &11400000\nMonoBehaviour:\n  m_Name: x\n"));
    CHECK_FALSE(SDEngine::Asset::LoadInputManager("--- !u!13 &1\nInputManager:\n  m_Axes: [\n"));
    CHECK_FALSE(
        SDEngine::Asset::LoadInputManager("--- !u!13 &1\nInputManager:\n  m_Axes:\n  - m_Name: A\n    type: 7\n"));
}

TEST_CASE("InputManagerFile settings of the runtime use the project asset")
{
    const SDEngine::Tests::TemporaryDirectory project;
    WriteText(SDEngine::Scene::GetInputManagerAssetPath(project.GetPath()), EDITED_ASSET);

    const SDEngine::Scene::InputAxisSettings settings = SDEngine::Scene::LoadInputAxisSettings(project.GetPath());

    REQUIRE(settings.axes.size() == 2);
    CHECK(settings.axes[0] == ExpectedSteer());
}

TEST_CASE("InputManagerFile settings of the runtime fall back to the default axes")
{
    const SDEngine::Tests::TemporaryDirectory project;
    CHECK(SDEngine::Scene::LoadInputAxisSettings(project.GetPath()).axes == SDEngine::Asset::DefaultInputAxes());
    CHECK(SDEngine::Scene::InputAxisSettings{}.axes == SDEngine::Asset::DefaultInputAxes());

    // 読めないファイルでも、再生を止めずに既定の軸で動く。
    WriteText(SDEngine::Scene::GetInputManagerAssetPath(project.GetPath()), "--- !u!13 &1\nInputManager: [\n");
    CHECK(SDEngine::Scene::LoadInputAxisSettings(project.GetPath()).axes == SDEngine::Asset::DefaultInputAxes());
}

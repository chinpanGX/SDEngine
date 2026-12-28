#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "EditorLink/Protocol/Messages.h"
#include "Runtime/App/SceneDocumentPatch.h"
#include "Scene/RenderSettings.h"
#include "Scene/SceneManagerTestScene.h"

// スクリプトがシーンを切り替えたあとは、実行中のシーンと違う .scene への編集を、断らずに捨てる。
namespace
{
    using SDEngine::Tests::MakeSceneYaml;
    using SDEngine::Tests::SceneSwitchFixture;

    constexpr std::string_view AMBIENT = "RenderSettings.m_AmbientIntensity";
    constexpr float B_AMBIENT = 2.0f;

    // A（環境光の強さは既定値）と B（強さ 2）。A で再生を始める。
    struct PatchFixture
    {
        PatchFixture()
        {
            this->base.AddScene("A", MakeSceneYaml(SDEngine::Tests::SCENE_A_ENTITIES));
            this->base.AddScene("B", MakeSceneYaml(SDEngine::Tests::SCENE_B_ENTITIES,
                                                   SDEngine::Scene::RenderSettings{.ambient_intensity = B_AMBIENT}));
            this->base.Start("A");
        }

        // スクリプトが name のシーンへ切り替える。切り替わったフレームまで進める。
        void SwitchTo(std::string name)
        {
            const std::string path = SceneSwitchFixture::PathOf(name);
            this->base.on_stage[static_cast<size_t>(SDEngine::FrameTiming::Simulation)] =
                [name = std::move(name), is_done = false](SDEngine::Scene::SystemContext& context) mutable {
                    if (!is_done)
                    {
                        is_done = true;
                        context.scene_manager->LoadScene(name);
                    }
                };
            this->base.RunFrame();
            this->base.RunFrame();
            REQUIRE(this->base.manager.GetActiveScene().path == path);
        }

        [[nodiscard]] bool Patch(std::optional<std::string_view> file, std::string_view path, double value)
        {
            return SDEngine::App::ApplySceneDocumentPatch(
                this->base.scene, this->base.manager, file,
                SDEngine::EditorLink::DocPatch{.guid = {}, .path = std::string(path), .value = value});
        }

        [[nodiscard]] float Ambient() const
        {
            return this->base.scene.GetRenderSettings().ambient_intensity;
        }

        SceneSwitchFixture base;
    };

    const std::string PATH_A = SceneSwitchFixture::PathOf("A");
    const std::string PATH_B = SceneSwitchFixture::PathOf("B");
}

TEST_CASE("scene document patch: another scene is discarded")
{
    PatchFixture fixture;
    fixture.SwitchTo("B");
    REQUIRE(fixture.Ambient() == doctest::Approx(B_AMBIENT));

    CHECK(fixture.Patch(PATH_A, AMBIENT, 5.0));
    CHECK(fixture.Ambient() == doctest::Approx(B_AMBIENT));
}

TEST_CASE("scene document patch: the active scene is patched")
{
    SUBCASE("最初のシーンを読み直したあとは、そのパスの編集を当てる")
    {
        PatchFixture fixture;
        fixture.SwitchTo("B");
        fixture.SwitchTo("A");
        CHECK(fixture.Patch(PATH_A, AMBIENT, 5.0));
        CHECK(fixture.Ambient() == doctest::Approx(5.0f));

        // 知らない項目の名前は、断りになる。
        CHECK_FALSE(fixture.Patch(PATH_A, "RenderSettings.m_Unknown", 3.0));
        CHECK(fixture.Ambient() == doctest::Approx(5.0f));
    }
    SUBCASE("パスは、大文字と小文字を区別せずに比べる")
    {
        PatchFixture fixture;
        fixture.SwitchTo("B");
        std::string upper = PATH_B;
        std::ranges::transform(upper, upper.begin(),
                               [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        CHECK(fixture.Patch(upper, AMBIENT, 5.0));
        CHECK(fixture.Ambient() == doctest::Approx(5.0f));
    }
}

TEST_CASE("scene document patch: without a switch nothing is discarded")
{
    // 切り替えていない。最初のシーンは保存していないので、パスは空。
    SDEngine::Scene::Scene scene;
    const SDEngine::Scene::SceneManager manager;
    REQUIRE(manager.GetActiveScene().path.empty());

    CHECK(SDEngine::App::ApplySceneDocumentPatch(
        scene, manager, PATH_A,
        SDEngine::EditorLink::DocPatch{.guid = {}, .path = std::string(AMBIENT), .value = 5.0}));
    CHECK(scene.GetRenderSettings().ambient_intensity == doctest::Approx(5.0f));
}

TEST_CASE("scene document patch: a scene missing from the table is discarded after a switch")
{
    SUBCASE("切り替えたあとは捨てる。最初のシーンを読み直したあとも捨てる")
    {
        PatchFixture fixture;
        fixture.SwitchTo("B");
        CHECK(fixture.Patch(std::nullopt, AMBIENT, 5.0));
        CHECK(fixture.Ambient() == doctest::Approx(B_AMBIENT));

        fixture.SwitchTo("A");
        const float before = fixture.Ambient();
        CHECK(fixture.Patch(std::nullopt, AMBIENT, 5.0));
        CHECK(fixture.Ambient() == doctest::Approx(before));
    }
    SUBCASE("切り替えていなければ、断りになる")
    {
        PatchFixture fixture;
        const float before = fixture.Ambient();
        CHECK_FALSE(fixture.Patch(std::nullopt, AMBIENT, 5.0));
        CHECK(fixture.Ambient() == doctest::Approx(before));
    }
}

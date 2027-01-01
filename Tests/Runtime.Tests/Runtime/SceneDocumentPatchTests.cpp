#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "EditorLink/Protocol/Messages.h"
#include "Runtime/App/SceneDocumentPatch.h"
#include "Scene/Light.h"
#include "Scene/RenderSettings.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SunLight.h"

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

    using SDEngine::Scene::SystemContext;
    using SDEngine::Tests::TestGuid;

    constexpr std::string_view SUN = "RenderSettings.m_Sun";
    constexpr uint32_t A1 = 101;
    constexpr uint32_t A2 = 102;

    // callback を Simulation で 1 回だけ呼ぶフレームを回す。
    void RunWith(SceneSwitchFixture& fixture, SceneSwitchFixture::Callback callback)
    {
        const size_t stage = static_cast<size_t>(SDEngine::FrameTiming::Simulation);
        fixture.on_stage[stage] = std::move(callback);
        fixture.RunFrame();
        fixture.on_stage[stage] = nullptr;
    }

    // name を重ねて足して、作り終えたフレームまで進める。
    void AddLoaded(SceneSwitchFixture& fixture, std::string_view name)
    {
        const uint32_t before = fixture.manager.GetSceneCount();
        RunWith(fixture, [name](SystemContext& context) {
            context.scene_manager->LoadScene(name, SDEngine::Scene::LoadSceneMode::Additive);
        });
        fixture.RunFrame();
        REQUIRE(fixture.manager.GetSceneCount() == before + 1);
    }

    // 一覧の index 番目を、今のシーンにする。
    void Activate(SceneSwitchFixture& fixture, uint32_t index)
    {
        bool has_changed = false;
        RunWith(fixture, [&has_changed, index](SystemContext& context) {
            const SDEngine::Scene::SceneInfo* row = context.scene_manager->GetSceneAt(index);
            has_changed = row != nullptr && context.scene_manager->SetActiveScene(context.scene, *row);
        });
        REQUIRE(has_changed);
    }

    // 一覧の index 番目を閉じて、閉じ終えたフレームまで進める。
    void Close(SceneSwitchFixture& fixture, uint32_t index)
    {
        std::shared_ptr<SDEngine::Scene::SceneLoadOperation> operation;
        RunWith(fixture, [&operation, index](SystemContext& context) {
            const SDEngine::Scene::SceneInfo* row = context.scene_manager->GetSceneAt(index);
            if (row != nullptr)
            {
                // 頼むと、一覧の行への参照が切れることがある。
                const SDEngine::Scene::SceneInfo target = *row;
                operation = context.scene_manager->UnloadSceneAsync(context.scene, target);
            }
        });
        REQUIRE(operation != nullptr);
        fixture.RunFrame();
        REQUIRE(operation->IsDone());
    }

    [[nodiscard]] bool PatchValue(SceneSwitchFixture& fixture, std::string_view file, std::string_view path,
                                  nlohmann::json value)
    {
        return SDEngine::App::ApplySceneDocumentPatch(
            fixture.scene, fixture.manager, file,
            SDEngine::EditorLink::DocPatch{.guid = {}, .path = std::string(path), .value = std::move(value)});
    }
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
    SDEngine::Scene::SceneManager manager;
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

TEST_CASE("scene document patch: a loaded scene keeps the edit")
{
    PatchFixture fixture;
    const float ambient_a = fixture.Ambient();
    REQUIRE(ambient_a != doctest::Approx(5.0f));
    AddLoaded(fixture.base, "B");
    Activate(fixture.base, 1);
    REQUIRE(fixture.Ambient() == doctest::Approx(B_AMBIENT));

    SUBCASE("A は 1 つ")
    {
        CHECK(fixture.Patch(PATH_A, AMBIENT, 5.0));
        // 今のシーンの値は変えない。
        CHECK(fixture.Ambient() == doctest::Approx(B_AMBIENT));
        Activate(fixture.base, 0);
        CHECK(fixture.Ambient() == doctest::Approx(5.0f));
    }
    SUBCASE("A が 2 つなら、元の GUID を持つ方だけを変える")
    {
        AddLoaded(fixture.base, "A");
        CHECK(fixture.Patch(PATH_A, AMBIENT, 5.0));
        CHECK(fixture.Ambient() == doctest::Approx(B_AMBIENT));
        Activate(fixture.base, 0);
        CHECK(fixture.Ambient() == doctest::Approx(5.0f));
        Activate(fixture.base, 2);
        CHECK(fixture.Ambient() == doctest::Approx(ambient_a));
    }
}

TEST_CASE("scene document patch: the copy with the original ids gets the edit")
{
    using SDEngine::Scene::Light;
    using SDEngine::Scene::Scene;
    SceneSwitchFixture fixture;
    // A1 は暗く、A2 は明るい。Sun Source は無いので、編集が当たらなければ A2 が太陽になる。
    fixture.AddScene("A", MakeSceneYaml(SDEngine::Tests::SCENE_A_ENTITIES, {}, [](Scene& scene) {
                         scene.FindEntity(TestGuid(A1))->Add(Light{.intensity = 1.0f});
                         scene.FindEntity(TestGuid(A2))->Add(Light{.intensity = 2.0f});
                     }));
    fixture.AddScene("B", MakeSceneYaml(SDEngine::Tests::SCENE_B_ENTITIES,
                                        SDEngine::Scene::RenderSettings{.ambient_intensity = B_AMBIENT}));
    fixture.Start("A");
    const float ambient_a = fixture.scene.GetRenderSettings().ambient_intensity;
    REQUIRE(ambient_a != doctest::Approx(5.0f));
    AddLoaded(fixture, "B");
    Activate(fixture, 1);

    // 編集が当たる行と、当たらない A の行。sun は、Sun Source にする元の GUID。
    uint32_t edited = 0;
    std::array<uint32_t, 2> others = {UINT32_MAX, UINT32_MAX};
    uint32_t sun = A1;
    SUBCASE("始めの A を閉じたあとに足した 3 つ目が、元の GUID を持つ")
    {
        AddLoaded(fixture, "A");
        Close(fixture, 0);
        AddLoaded(fixture, "A");
        // 一覧は B、A（2 つ目）、A（3 つ目）。
        edited = 2;
        others[0] = 1;
    }
    SUBCASE("始めの A の物を消したあとに足した 2 つ目が、元の GUID を持つ")
    {
        RunWith(fixture, [](SystemContext& context) {
            context.scene.Destroy(TestGuid(A1));
            context.scene.Destroy(TestGuid(A2));
        });
        AddLoaded(fixture, "A");
        // 一覧は A（始め）、B、A（2 つ目）。
        edited = 2;
        others[0] = 0;
    }
    SUBCASE("残した A1 と重なる 2 つ目は、付け直した数が 3 つ目より少ない")
    {
        RunWith(fixture, [](SystemContext& context) {
            context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(A1)));
        });
        Close(fixture, 0);
        AddLoaded(fixture, "A");
        AddLoaded(fixture, "A");
        // 一覧は B、A（2 つ目）、A（3 つ目）。
        edited = 1;
        others[0] = 2;
        sun = A2;
    }
    const int64_t sun_file_id = SDEngine::Scene::EntityFileId(TestGuid(sun));
    CHECK(PatchValue(fixture, PATH_A, AMBIENT, 5.0));
    CHECK(PatchValue(fixture, PATH_A, SUN, sun_file_id));
    CHECK(fixture.scene.GetRenderSettings().ambient_intensity == doctest::Approx(B_AMBIENT));

    Activate(fixture, edited);
    CHECK(fixture.scene.GetRenderSettings().ambient_intensity == doctest::Approx(5.0f));
    CHECK(fixture.scene.GetRenderSettings().sun_file_id == sun_file_id);
    const auto light = SDEngine::Scene::ResolveSunLight(fixture.scene);
    REQUIRE(light.has_value());
    CHECK(light->GetGuid() == TestGuid(sun));
    for (const uint32_t index : others)
    {
        if (index == UINT32_MAX)
        {
            continue;
        }
        CAPTURE(index);
        Activate(fixture, index);
        CHECK(fixture.scene.GetRenderSettings().ambient_intensity == doctest::Approx(ambient_a));
        CHECK(fixture.scene.GetRenderSettings().sun_file_id == 0);
    }
}

TEST_CASE("scene document patch: an unloaded scene is discarded")
{
    PatchFixture fixture;
    AddLoaded(fixture.base, "B");
    Close(fixture.base, 0);
    REQUIRE(fixture.Ambient() == doctest::Approx(B_AMBIENT));

    CHECK(fixture.Patch(PATH_A, AMBIENT, 5.0));
    CHECK(fixture.Ambient() == doctest::Approx(B_AMBIENT));
}

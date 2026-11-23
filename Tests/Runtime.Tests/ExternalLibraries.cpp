// 外部ライブラリ（NuGet と git submodule）が include でき、リンクできることの確認。
// 各ライブラリを使う機能のテストが入ったら、この土台のテストは消してよい。
#define USE_PIX

#include <cstdint>
#include <string>

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <D3D12MemAlloc.h>
#include <DirectXTex.h>
#include <cgltf.h>
#include <dxcapi.h>
#include <entt/entt.hpp>
#include <imgui.h>
// ImGuizmo.h は imgui.h を自分では読まないので、imgui.h のあとに置く
#include <ImGuizmo.h>
#include <meshoptimizer.h>
#include <nlohmann/json.hpp>
#include <pix3.h>
#include <ryml.hpp>
#include <ufbx.h>

#include <doctest/doctest.h>

TEST_CASE("Agility SDK headers come before the Windows SDK ones")
{
    // Windows SDK 10.0.26100 の d3d12.h は 620 より古い。620 なら Agility SDK のヘッダを読んでいる（D-ENG-02）
    CHECK(D3D12_SDK_VERSION == 620);
}

TEST_CASE("DXC loads and creates a compiler")
{
    Microsoft::WRL::ComPtr<IDxcCompiler3> compiler;
    const HRESULT hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler));
    CHECK(SUCCEEDED(hr));
    CHECK(compiler != nullptr);
}

TEST_CASE("DirectXTex links")
{
    DirectX::ScratchImage image;
    const HRESULT hr = image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, 4, 4, 1, 1);
    CHECK(SUCCEEDED(hr));
    CHECK(image.GetImageCount() == 1);
}

TEST_CASE("WinPixEventRuntime links")
{
    PIXBeginEvent(PIX_COLOR(255, 0, 0), "ExternalLibraries");
    PIXEndEvent();
    CHECK(true);
}

TEST_CASE("header-only and source libraries are visible")
{
    entt::registry registry;
    const entt::entity entity = registry.create();
    registry.emplace<int>(entity, 42);
    CHECK(registry.get<int>(entity) == 42);

    const nlohmann::json json = nlohmann::json::parse(R"({"name":"SDEngine"})", nullptr, false);
    CHECK(json.value("name", std::string()) == "SDEngine");

    const D3D12MA::ALLOCATOR_DESC allocator_desc = {};
    CHECK(allocator_desc.pDevice == nullptr);

    const cgltf_options gltf_options = {};
    CHECK(gltf_options.type == cgltf_file_type_invalid);

    CHECK(MESHOPTIMIZER_VERSION >= 1000);
    CHECK(IMGUI_VERSION_NUM >= 19300);
#ifdef IMGUI_HAS_DOCK
    CHECK(true);
#else
    CHECK_MESSAGE(false, "Dear ImGui is not the docking branch");
#endif
    CHECK(sizeof(ImGuizmo::OPERATION) > 0);
}

TEST_CASE("ufbx and meshoptimizer (built in Asset) link")
{
    // ufbx は、存在しないファイルをエラーで返す（Asset がビルドした ufbx.c にリンクできている）
    ufbx_error error = {};
    ufbx_scene* scene = ufbx_load_file("no-such-file.fbx", nullptr, &error);
    CHECK(scene == nullptr);
    CHECK(error.type == UFBX_ERROR_FILE_NOT_FOUND);

    // meshoptimizer: 同じ頂点を 1 つにまとめる（Asset がビルドした indexgenerator.cpp にリンクできている）
    const float vertices[4] = {1.0f, 2.0f, 1.0f, 3.0f};
    unsigned int remap[4] = {};
    CHECK(meshopt_generateVertexRemap(remap, nullptr, 4, vertices, 4, sizeof(float)) == 3);
}

TEST_CASE("rapidyaml reads YAML and reports a broken file as an exception that can be caught")
{
    const ryml::Tree tree = ryml::parse_in_arena("guid: 0123456789abcdef\n");
    CHECK(tree["guid"].val() == "0123456789abcdef");

    // rapidyaml のエラーのコールバックは戻れない。例外で受け、呼んだ場所で捕まえる（D-ENG-14）
    bool caught = false;
    try
    {
        const ryml::Tree broken = ryml::parse_in_arena("list: [1, 2\nkey: {\n");
        static_cast<void>(broken);
    }
    catch (const c4::yml::ExceptionParse&)
    {
        caught = true;
    }
    CHECK(caught);
}

// ビルドが決めたとおりのヘッダとライブラリの版を読んでいることの確認。
#include <windows.h>

#include <d3d12.h>
#include <imgui.h>

#include <doctest/doctest.h>

TEST_CASE("Agility SDK headers come before the Windows SDK ones")
{
    // Windows SDK 10.0.26100 の d3d12.h は 620 より古い。620 なら Agility SDK のヘッダを読んでいる（D-ENG-02）
    CHECK(D3D12_SDK_VERSION == 620);
}

TEST_CASE("Dear ImGui is the docking branch")
{
    // D-ENG-08
#ifdef IMGUI_HAS_DOCK
    CHECK(true);
#else
    CHECK_MESSAGE(false, "Dear ImGui is not the docking branch");
#endif
}

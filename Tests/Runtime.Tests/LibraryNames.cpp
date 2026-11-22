#include <ostream>
#include <string_view>

#include <doctest/doctest.h>

#include "Asset/Asset.h"
#include "Core/Core.h"
#include "RenderHardwareInterface/RenderHardwareInterface.h"
#include "RenderPipeline/RenderPipeline.h"
#include "Scene/Scene.h"

// RenderGraph 以外のライブラリがリンクできることの確認（RenderGraph
// は機能のテストがリンクを確かめる）。機能のテストが入ったら、この土台のテストは消してよい。
TEST_CASE("each runtime library links and reports its name")
{
    CHECK(std::string_view(SDEngine::Core::LibraryName()) == "Core");
    CHECK(std::string_view(SDEngine::RenderHardwareInterface::LibraryName()) == "RenderHardwareInterface");
    CHECK(std::string_view(SDEngine::Asset::LibraryName()) == "Asset");
    CHECK(std::string_view(SDEngine::RenderPipeline::LibraryName()) == "RenderPipeline");
}

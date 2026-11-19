#include <ostream>
#include <string_view>

#include <doctest/doctest.h>

#include "Asset/Asset.h"
#include "Core/Core.h"
#include "RHI/RHI.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/RenderPipeline.h"
#include "Scene/Scene.h"

// 6 つのライブラリがすべてリンクできることの確認。機能のテストが入ったら、この土台のテストは消してよい。
TEST_CASE("each runtime library links and reports its name")
{
    CHECK(std::string_view(SD::Core::LibraryName()) == "Core");
    CHECK(std::string_view(SD::RHI::LibraryName()) == "RHI");
    CHECK(std::string_view(SD::RenderGraph::LibraryName()) == "RenderGraph");
    CHECK(std::string_view(SD::Asset::LibraryName()) == "Asset");
    CHECK(std::string_view(SD::Scene::LibraryName()) == "Scene");
    CHECK(std::string_view(SD::RenderPipeline::LibraryName()) == "RenderPipeline");
}

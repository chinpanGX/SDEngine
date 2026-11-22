#include <algorithm>
#include <string>

#include <doctest/doctest.h>

#include "Common/TemporaryDirectory.h"
#include "Core/Async.h"
#include "Core/SyncWait.h"
#include "Core/TaskScheduler.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

TEST_CASE("ShaderCompiler compiles a vertex shader for SM 6.6")
{
    SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
    const auto directory = SDEngine::RenderHardwareInterface::GetShaderDirectory();
    REQUIRE(directory.has_value());
    const auto binary = compiler.Compile(*directory / "Triangle.hlsl", "VSMain",
                                         SDEngine::RenderHardwareInterface::ShaderStage::Vertex);
    REQUIRE(binary.has_value());
    CHECK(!binary->bytes.empty());
}

TEST_CASE("ShaderCompiler returns the compiler message for a broken shader")
{
    SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
    const auto binary = compiler.CompileSource("float4 VSMain() : SV_Position { return oops; }", "VSMain",
                                               SDEngine::RenderHardwareInterface::ShaderStage::Vertex);
    REQUIRE_FALSE(binary.has_value());
    CHECK(binary.error().message.find("oops") != std::string::npos);
}

TEST_CASE("ShaderCompiler resolves #include and records the included files")
{
    SDEngine::Tests::TemporaryDirectory directory;
    SDEngine::Tests::WriteTextFile(directory.GetPath() / "Common.hlsli",
                                   "static const float4 TINT = float4(1, 0, 0, 1);");
    SDEngine::Tests::WriteTextFile(directory.GetPath() / "Main.hlsl",
                                   "#include \"Common.hlsli\"\nfloat4 PSMain() : SV_Target { return TINT; }");

    SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
    const auto binary = compiler.Compile(directory.GetPath() / "Main.hlsl", "PSMain",
                                         SDEngine::RenderHardwareInterface::ShaderStage::Pixel);
    REQUIRE(binary.has_value());
    CHECK(!binary->bytes.empty());
    REQUIRE(binary->dependencies.size() == 1);
    CHECK(binary->dependencies[0].ends_with("Common.hlsli"));
}

TEST_CASE("ShaderCompiler resolves #include when the source path is relative")
{
    SDEngine::Tests::TemporaryDirectory directory;
    SDEngine::Tests::WriteTextFile(directory.GetPath() / "Common.hlsli",
                                   "static const float4 TINT = float4(1, 0, 0, 1);");
    SDEngine::Tests::WriteTextFile(directory.GetPath() / "Main.hlsl",
                                   "#include \"Common.hlsli\"\nfloat4 PSMain() : SV_Target { return TINT; }");

    std::error_code error;
    const auto relative_path =
        std::filesystem::relative(directory.GetPath() / "Main.hlsl", std::filesystem::current_path(), error);
    REQUIRE_FALSE(error);
    REQUIRE(relative_path.is_relative());

    SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
    const auto binary =
        compiler.Compile(relative_path, "PSMain", SDEngine::RenderHardwareInterface::ShaderStage::Pixel);
    REQUIRE(binary.has_value());
    REQUIRE(binary->dependencies.size() == 1);
    CHECK(binary->dependencies[0].ends_with("Common.hlsli"));
}

TEST_CASE("ShaderCompiler names the file and the line in a compiler error")
{
    SDEngine::Tests::TemporaryDirectory directory;
    SDEngine::Tests::WriteTextFile(directory.GetPath() / "Broken.hlsl",
                                   "\nfloat4 PSMain() : SV_Target { return oops; }");

    SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
    const auto binary = compiler.Compile(directory.GetPath() / "Broken.hlsl", "PSMain",
                                         SDEngine::RenderHardwareInterface::ShaderStage::Pixel);
    REQUIRE_FALSE(binary.has_value());
    CHECK(binary.error().message.find("Broken.hlsl:2") != std::string::npos);
}

TEST_CASE("ShaderCompiler can compile on a worker thread") // D-ENG-53
{
    SDEngine::TaskScheduler scheduler;
    const auto directory = SDEngine::RenderHardwareInterface::GetShaderDirectory();
    REQUIRE(directory.has_value());
    const auto path = *directory / "Triangle.hlsl";
    const auto compiled = SDEngine::SyncWait(SDEngine::Async::RunOnThreadPool([path] {
        SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
        return compiler.Compile(path, "VSMain", SDEngine::RenderHardwareInterface::ShaderStage::Vertex);
    }));
    CHECK(compiled.has_value());
}

TEST_CASE("ShaderCompiler can compile on several workers at the same time")
{
    SDEngine::TaskScheduler scheduler;
    const auto directory = SDEngine::RenderHardwareInterface::GetShaderDirectory();
    REQUIRE(directory.has_value());
    const auto path = *directory / "Triangle.hlsl";
    std::vector<SDEngine::Task<bool>> tasks;
    for (uint32_t index = 0; index < 4; ++index)
    {
        tasks.push_back(SDEngine::Async::RunOnThreadPool([path] {
            SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
            return compiler.Compile(path, "PSMain", SDEngine::RenderHardwareInterface::ShaderStage::Pixel).has_value();
        }));
    }
    const auto results = SDEngine::SyncWait(SDEngine::Async::WhenAll(std::move(tasks)));
    CHECK(std::ranges::all_of(results, [](bool succeeded) { return succeeded; }));
}

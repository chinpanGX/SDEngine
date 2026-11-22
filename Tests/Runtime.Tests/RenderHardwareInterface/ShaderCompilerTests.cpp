#include <doctest/doctest.h>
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

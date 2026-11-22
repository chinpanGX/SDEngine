#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ShaderTestSupport.h"
#include "Common/TemporaryDirectory.h"
#include "RenderHardwareInterface/PipelineCache.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace
{
    using SDEngine::RenderHardwareInterface::Format;
    using SDEngine::RenderHardwareInterface::GraphicsPipelineDesc;
    using SDEngine::RenderHardwareInterface::PipelineCache;
    using SDEngine::RenderHardwareInterface::ShaderBinary;
    using SDEngine::RenderHardwareInterface::ShaderCompiler;
    using SDEngine::RenderHardwareInterface::ShaderStage;

    GraphicsPipelineDesc MakeDesc(const std::filesystem::path& file)
    {
        return {.vertex = {file.string(), "VSMain"}, .pixel = {file.string(), "PSMain"}, .format = Format::Rgba8Unorm};
    }

    struct CompiledPair
    {
        ShaderBinary vertex;
        ShaderBinary pixel;
    };

    CompiledPair CompileFile(const std::filesystem::path& file)
    {
        ShaderCompiler compiler;
        auto vertex = compiler.Compile(file, "VSMain", ShaderStage::Vertex);
        auto pixel = compiler.Compile(file, "PSMain", ShaderStage::Pixel);
        REQUIRE(vertex.has_value());
        REQUIRE(pixel.has_value());
        return {std::move(*vertex), std::move(*pixel)};
    }
}

TEST_CASE("the same pipeline settings create the PSO only once")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto file = directory.GetPath() / "Red.hlsl";
    SDEngine::Tests::WriteTextFile(file, SDEngine::Tests::MakeColorShader("float4(1, 0, 0, 1)"));
    SDEngine::Tests::ColorProbe probe;
    PipelineCache cache(probe.GetDevice(), probe.GetRoot());
    const auto compiled = CompileFile(file);

    const auto first = cache.GetOrCreate(MakeDesc(file), compiled.vertex, compiled.pixel);
    const auto second = cache.GetOrCreate(MakeDesc(file), compiled.vertex, compiled.pixel);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(*first == *second);
    CHECK(cache.GetCount() == 1);
    CHECK(&cache.Get(*first) == &cache.Get(*second));
    CHECK(cache.Find(MakeDesc(file)) == *first);
}

TEST_CASE("different pipeline settings create different PSOs")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto red = directory.GetPath() / "Red.hlsl";
    const auto green = directory.GetPath() / "Green.hlsl";
    SDEngine::Tests::WriteTextFile(red, SDEngine::Tests::MakeColorShader("float4(1, 0, 0, 1)"));
    SDEngine::Tests::WriteTextFile(green, SDEngine::Tests::MakeColorShader("float4(0, 1, 0, 1)"));
    SDEngine::Tests::ColorProbe probe;
    PipelineCache cache(probe.GetDevice(), probe.GetRoot());
    const auto red_binaries = CompileFile(red);
    const auto green_binaries = CompileFile(green);

    const auto first = cache.GetOrCreate(MakeDesc(red), red_binaries.vertex, red_binaries.pixel);
    const auto second = cache.GetOrCreate(MakeDesc(green), green_binaries.vertex, green_binaries.pixel);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK_FALSE(*first == *second);
    CHECK(cache.GetCount() == 2);
    CHECK_FALSE(cache.Find({.vertex = {"missing.hlsl", "VSMain"}, .pixel = {"missing.hlsl", "PSMain"}}).has_value());
}

TEST_CASE("Replace changes what Get returns, and keeps the handle")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto file = directory.GetPath() / "Color.hlsl";
    SDEngine::Tests::WriteTextFile(file, SDEngine::Tests::MakeColorShader("float4(1, 0, 0, 1)"));
    SDEngine::Tests::ColorProbe probe;
    PipelineCache cache(probe.GetDevice(), probe.GetRoot());
    const auto red = CompileFile(file);
    const auto handle = cache.GetOrCreate(MakeDesc(file), red.vertex, red.pixel);
    REQUIRE(handle.has_value());
    CHECK(SDEngine::Tests::IsColor(probe.Draw(cache.Get(*handle)), 255, 0, 0));

    SDEngine::Tests::WriteTextFile(file, SDEngine::Tests::MakeColorShader("float4(0, 0, 1, 1)"));
    const auto blue = CompileFile(file);
    REQUIRE(cache.Replace(*handle, blue.vertex, blue.pixel).has_value());

    CHECK(SDEngine::Tests::IsColor(probe.Draw(cache.Get(*handle)), 0, 0, 255));
    CHECK(cache.GetCount() == 1);
    CHECK(probe.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("FindAffected returns the PSOs that use a changed file or an included file")
{
    SDEngine::Tests::TemporaryDirectory directory;
    const auto included = directory.GetPath() / "Color.hlsli";
    const auto using_include = directory.GetPath() / "UsesInclude.hlsl";
    const auto plain = directory.GetPath() / "Plain.hlsl";
    SDEngine::Tests::WriteTextFile(included, "static const float4 COLOR = float4(1, 0, 0, 1);");
    SDEngine::Tests::WriteTextFile(using_include,
                                   SDEngine::Tests::MakeColorShader("COLOR").insert(0, "#include \"Color.hlsli\"\n"));
    SDEngine::Tests::WriteTextFile(plain, SDEngine::Tests::MakeColorShader("float4(0, 1, 0, 1)"));
    SDEngine::Tests::ColorProbe probe;
    PipelineCache cache(probe.GetDevice(), probe.GetRoot());
    const auto include_binaries = CompileFile(using_include);
    const auto plain_binaries = CompileFile(plain);
    const auto include_handle =
        cache.GetOrCreate(MakeDesc(using_include), include_binaries.vertex, include_binaries.pixel);
    const auto plain_handle = cache.GetOrCreate(MakeDesc(plain), plain_binaries.vertex, plain_binaries.pixel);
    REQUIRE(include_handle.has_value());
    REQUIRE(plain_handle.has_value());

    const std::vector<std::string> only_include = {included.string()};
    const auto by_include = cache.FindAffected(only_include);
    REQUIRE(by_include.size() == 1);
    CHECK(by_include[0] == *include_handle);

    const std::vector<std::string> only_plain = {plain.string()};
    const auto by_plain = cache.FindAffected(only_plain);
    REQUIRE(by_plain.size() == 1);
    CHECK(by_plain[0] == *plain_handle);

    const std::vector<std::string> unrelated = {(directory.GetPath() / "Other.hlsl").string()};
    CHECK(cache.FindAffected(unrelated).empty());
    CHECK(cache.FindAffected({}).empty());
}

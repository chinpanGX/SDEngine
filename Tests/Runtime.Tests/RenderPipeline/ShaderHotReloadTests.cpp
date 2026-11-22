#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <regex>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Common/ShaderTestSupport.h"
#include "Common/TaskTestHelpers.h"
#include "Common/TemporaryDirectory.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "RenderHardwareInterface/PipelineCache.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/ShaderHotReload.h"

namespace
{
    using SDEngine::RenderHardwareInterface::Format;
    using SDEngine::RenderHardwareInterface::GraphicsPipelineDesc;
    using SDEngine::RenderHardwareInterface::PipelineCache;
    using SDEngine::RenderHardwareInterface::PipelineHandle;
    using SDEngine::RenderHardwareInterface::ShaderCompiler;
    using SDEngine::RenderHardwareInterface::ShaderStage;
    using SDEngine::RenderPipeline::ShaderHotReload;
    using SDEngine::RenderPipeline::ShaderHotReloadOptions;
    using SDEngine::Tests::IsColor;
    using SDEngine::Tests::MakeColorShader;

    struct Color
    {
        std::string_view expression;
        int32_t red;
        int32_t green;
        int32_t blue;
    };

    constexpr Color RED = {"float4(1, 0, 0, 1)", 255, 0, 0};
    constexpr Color GREEN = {"float4(0, 1, 0, 1)", 0, 255, 0};
    constexpr Color BLUE = {"float4(0, 0, 1, 1)", 0, 0, 255};

    // frame ごとに Update と段階を回し、condition が真になるまで続ける。5 秒で終わらなければ失敗にする。
    template <typename Condition>
    void RunFramesUntil(SDEngine::TaskScheduler& scheduler, ShaderHotReload& reload, Condition condition)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!condition())
        {
            REQUIRE_MESSAGE(std::chrono::steady_clock::now() < deadline, "5 秒たっても条件が真にならなかった");
            reload.Update();
            SDEngine::Tests::RunFrame(scheduler);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    struct Scene
    {
        explicit Scene(const std::filesystem::path& file, const Color& color)
        {
            SDEngine::Tests::WriteTextFile(file, MakeColorShader(color.expression));
            ShaderCompiler compiler;
            auto vertex = compiler.Compile(file, "VSMain", ShaderStage::Vertex);
            auto pixel = compiler.Compile(file, "PSMain", ShaderStage::Pixel);
            REQUIRE(vertex.has_value());
            REQUIRE(pixel.has_value());
            this->cache = std::make_unique<PipelineCache>(probe.GetDevice(), probe.GetRoot());
            const auto created = this->cache->GetOrCreate(GraphicsPipelineDesc{.vertex = {file.string(), "VSMain"},
                                                                               .pixel = {file.string(), "PSMain"},
                                                                               .format = Format::Rgba8Unorm},
                                                          *vertex, *pixel);
            REQUIRE(created.has_value());
            this->handle = *created;
        }

        // 破棄の順番: 先に reload（cache を使う）、次に cache、最後に probe の中のデバイス。
        SDEngine::Tests::ColorProbe probe;
        std::unique_ptr<PipelineCache> cache;
        PipelineHandle handle;
    };

    // 受け入れ条件 2。ログのエラー行は、子プロセスの標準エラーで確かめる。
    void RunBrokenShaderScenario()
    {
        SDEngine::TaskScheduler scheduler;
        SDEngine::Tests::TemporaryDirectory directory;
        const auto file = directory.GetPath() / "HotReload.hlsl";
        Scene scene(file, RED);
        std::atomic<uint32_t> compile_calls = 0;
        ShaderHotReloadOptions options;
        options.compile = [&compile_calls](const std::filesystem::path& path, std::string_view entry_point,
                                           ShaderStage stage) {
            ++compile_calls;
            ShaderCompiler compiler;
            return compiler.Compile(path, entry_point, stage);
        };
        auto reload = ShaderHotReload::Create(*scene.cache, directory.GetPath(), std::move(options));
        REQUIRE(reload.has_value());
        REQUIRE(IsColor(scene.probe.Draw(scene.cache->Get(scene.handle)), RED.red, RED.green, RED.blue));
        ID3D12PipelineState* const before = scene.cache->Get(scene.handle).Get();

        SDEngine::Tests::WriteTextFile(file, MakeColorShader("oops"));
        RunFramesUntil(scheduler, **reload,
                       [&] { return compile_calls.load() >= 1 && (*reload)->GetReloadingCount() == 0; });
        // 保存の通知が複数回来ても、前の PSO のまま続くことを確かめるために、少し回し続ける。
        for (uint32_t frame = 0; frame < 30; ++frame)
        {
            (*reload)->Update();
            SDEngine::Tests::RunFrame(scheduler);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        RunFramesUntil(scheduler, **reload, [&] { return (*reload)->GetReloadingCount() == 0; });

        CHECK(scene.cache->Get(scene.handle).Get() == before);
        CHECK(IsColor(scene.probe.Draw(scene.cache->Get(scene.handle)), RED.red, RED.green, RED.blue));
        CHECK(scene.probe.GetDevice().GetDebugMessageCount() == 0);
    }
}

// 子プロセスでだけ実行する。標準エラーに出るログの行を、親が確かめる。
TEST_CASE("child: broken shader hot reload logs the compiler error" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    RunBrokenShaderScenario();
}

TEST_CASE("a broken shader keeps the previous PSO and logs the compiler error") // 受け入れ条件 2
{
    RunBrokenShaderScenario();

    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: broken shader hot reload logs the compiler error");
    INFO(result.output);
    CHECK(result.exit_code == 0);
    // ログのエラー行に、ファイル名と行番号が出る。
    CHECK(std::regex_search(result.output, std::regex(R"(\[ERROR\].*HotReload\.hlsl:[0-9]+)")));
}

TEST_CASE("the PSO is replaced on the main thread after compiling on a worker") // D-ENG-53
{
    SDEngine::TaskScheduler scheduler;
    SDEngine::Tests::TemporaryDirectory directory;
    const auto file = directory.GetPath() / "Thread.hlsl";
    Scene scene(file, RED);

    std::atomic<uint32_t> compile_calls = 0;
    std::atomic<uint32_t> compile_calls_on_worker = 0;
    uint32_t replaced_count = 0;
    bool replaced_on_main_thread = true;
    ShaderHotReloadOptions options;
    options.compile = [&](const std::filesystem::path& path, std::string_view entry_point, ShaderStage stage) {
        ++compile_calls;
        if (scheduler.IsWorkerThread(std::this_thread::get_id()))
        {
            ++compile_calls_on_worker;
        }
        ShaderCompiler compiler;
        return compiler.Compile(path, entry_point, stage);
    };
    options.on_replaced = [&](PipelineHandle) {
        ++replaced_count;
        replaced_on_main_thread = replaced_on_main_thread && scheduler.IsMainThread();
    };
    auto reload = ShaderHotReload::Create(*scene.cache, directory.GetPath(), std::move(options));
    REQUIRE(reload.has_value());

    SDEngine::Tests::WriteTextFile(file, MakeColorShader(GREEN.expression));
    RunFramesUntil(scheduler, **reload, [&] { return replaced_count >= 1; });

    CHECK(compile_calls.load() >= 2);
    CHECK(compile_calls_on_worker.load() == compile_calls.load());
    CHECK(replaced_on_main_thread);
    CHECK(IsColor(scene.probe.Draw(scene.cache->Get(scene.handle)), GREEN.red, GREEN.green, GREEN.blue));
    CHECK(scene.probe.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("a change during a compile triggers exactly one more compile")
{
    SDEngine::TaskScheduler scheduler;
    SDEngine::Tests::TemporaryDirectory directory;
    const auto file = directory.GetPath() / "Dirty.hlsl";
    Scene scene(file, RED);

    std::atomic<uint32_t> vertex_compiles = 0;
    std::atomic<bool> release_first_compile = false;
    uint32_t replaced_count = 0;
    ShaderHotReloadOptions options;
    options.compile = [&](const std::filesystem::path& path, std::string_view entry_point, ShaderStage stage) {
        if (stage == ShaderStage::Vertex && vertex_compiles.fetch_add(1) == 0)
        {
            // 1 回目のコンパイルを、2 回目の変更が届くまで止める。
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!release_first_compile.load() && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        ShaderCompiler compiler;
        return compiler.Compile(path, entry_point, stage);
    };
    options.on_replaced = [&](PipelineHandle) { ++replaced_count; };
    auto reload = ShaderHotReload::Create(*scene.cache, directory.GetPath(), std::move(options));
    REQUIRE(reload.has_value());

    SDEngine::Tests::WriteTextFile(file, MakeColorShader(GREEN.expression));
    RunFramesUntil(scheduler, **reload, [&] { return vertex_compiles.load() >= 1; });
    // 1 回目のコンパイルが止まっているあいだに、2 回、続けて変更する。
    SDEngine::Tests::WriteTextFile(file, MakeColorShader(BLUE.expression));
    SDEngine::Tests::WriteTextFile(file, MakeColorShader(std::string(BLUE.expression) + " "));
    for (uint32_t frame = 0; frame < 50; ++frame)
    {
        (*reload)->Update();
        SDEngine::Tests::RunFrame(scheduler);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    release_first_compile = true;
    RunFramesUntil(scheduler, **reload, [&] { return replaced_count >= 2 && (*reload)->GetReloadingCount() == 0; });

    CHECK(vertex_compiles.load() == 2);
    CHECK(replaced_count == 2);
    CHECK(IsColor(scene.probe.Draw(scene.cache->Get(scene.handle)), BLUE.red, BLUE.green, BLUE.blue));
}

TEST_CASE("hot reload reaches the first submitted frame within 1.0 s, 10 times") // 受け入れ条件 1
{
    SDEngine::TaskScheduler scheduler;
    SDEngine::Tests::TemporaryDirectory directory;
    const auto file = directory.GetPath() / "Timing.hlsl";
    Scene scene(file, RED);
    auto reload = ShaderHotReload::Create(*scene.cache, directory.GetPath());
    REQUIRE(reload.has_value());

    constexpr std::array<Color, 3> COLORS = {GREEN, BLUE, RED};
    std::vector<double> seconds;
    for (uint32_t index = 0; index < 10; ++index)
    {
        const Color& color = COLORS[index % COLORS.size()];
        // 前の回が終わってから、次の変更を始める。
        RunFramesUntil(scheduler, **reload, [&] { return (*reload)->GetReloadingCount() == 0; });

        SDEngine::Tests::WriteTextFile(file, MakeColorShader(color.expression));
        const auto modified =
            std::chrono::clock_cast<std::chrono::system_clock>(std::filesystem::last_write_time(file));

        // 変更の受け取り、ワーカーでのコンパイル、差し替え、描画、提出を、フレームごとに繰り返す。
        bool reached = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!reached && std::chrono::steady_clock::now() < deadline)
        {
            (*reload)->Update();
            SDEngine::Tests::RunFrame(scheduler);
            const auto pixel = scene.probe.Draw(scene.cache->Get(scene.handle));
            if (IsColor(pixel, color.red, color.green, color.blue))
            {
                reached = true;
                seconds.push_back(std::chrono::duration<double>(scene.probe.GetLastSubmitTime() - modified).count());
            }
        }
        REQUIRE_MESSAGE(reached, "5 秒たっても新しい PSO で描けなかった: ", index);
    }

    const double max_seconds = std::ranges::max(seconds);
    std::string all_seconds;
    for (const double value : seconds)
    {
        all_seconds += std::format(" {:.3f}", value);
    }
    SDEngine::LogInfo(std::format("hot reload seconds:{}", all_seconds));
    SDEngine::LogInfo(std::format("hot reload max seconds: {:.3f}", max_seconds));
    MESSAGE("hot reload max seconds: " << max_seconds);
    CHECK(max_seconds <= 1.0);
    CHECK(scene.probe.GetDevice().GetDebugMessageCount() == 0);
}

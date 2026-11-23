#include "Runtime/App/RuntimeApp.h"

#include <format>

#include "Core/Log.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/DebugTools.h"
#include "Runtime/App/EditorConnection.h"
#include "Runtime/App/FrameLoop.h"
#include "Runtime/App/GraphicsContext.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/App/SceneViewTools.h"

namespace SDEngine::App
{
    namespace
    {
        int32_t Shutdown(FrameContext& context)
        {
            GraphicsContext& graphics = context.graphics;
            DebugTools& debug = context.debug;
            SceneRender& render = context.render;
            // スワップチェーンが使っているバッファを GPU が終えてから壊す。
            if (const auto waited = graphics.frames->WaitIdle(); !waited)
            {
                LogError(std::format("終わりの GPU の待ちに失敗した: {}", DescribeHresult(waited.error())));
                return 1;
            }
            if (debug.latency)
            {
                // 100 組そろう前に終わったときも、あるぶんを残す。
                debug.latency->Poll(*graphics.frames);
                debug.latency->WriteOutput();
            }
            graphics.guid_textures->Clear();
            graphics.asset_textures->Collect();
            if (render.scene_view)
            {
                render.scene_view->library.ReleaseAll(render.scene_view->uploader);
                render.scene_view->uploader.Collect();
                render.scene_view->textures.Collect();
            }
            const uint32_t errors = graphics.device->GetDebugErrorCount();
            const uint32_t warnings = graphics.device->GetDebugWarningCount();
            LogInfo(std::format("描いたフレーム: {}", context.frame));
            LogMemoryUsage(*graphics.device);
            LogInfo(std::format("Debug Layer: エラー {}、警告 {}", errors, warnings));
            if (context.exit_request)
            {
                return *context.exit_request;
            }
            // Debug Layer のエラーと警告を 0 にする決まり（NFR-02）を、RunTests.bat が終了コードで確かめる。
            return errors + warnings == 0 ? 0 : 1;
        }
    } // namespace

    int32_t RunApp(const CommandLineOptions& options)
    {
        // 作る順に並べる。局所変数は逆順に壊れるので、メンバーの宣言の順と同じ壊す順になる。
        auto scene = SceneSource::Create(options);
        if (!scene)
        {
            return scene.error();
        }
        auto connection = EditorConnection::Create(options, **scene);
        if (!connection)
        {
            return connection.error();
        }
        auto graphics = GraphicsContext::Create(options, **scene, **connection);
        if (!graphics)
        {
            return graphics.error();
        }
        auto view_tools = SceneViewTools::Create(options, **scene, **connection, **graphics);
        if (!view_tools)
        {
            return view_tools.error();
        }
        auto debug = DebugTools::Create(options, **scene, **connection, **graphics);
        if (!debug)
        {
            return debug.error();
        }
        auto render = SceneRender::Create(options, **scene, **view_tools, **graphics);
        if (!render)
        {
            return render.error();
        }
        FrameContext context{.options = options,
                             .scene = **scene,
                             .connection = **connection,
                             .graphics = **graphics,
                             .view_tools = **view_tools,
                             .debug = **debug,
                             .render = **render};
        if (const auto code = RunFrameLoop(context))
        {
            return *code;
        }
        return Shutdown(context);
    }
} // namespace SDEngine::App

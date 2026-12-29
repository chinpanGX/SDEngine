#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Thread.h"
#include "Core/Window.h"
#include "EditorLink/ChildWindowSurface.h"
#include "EditorLink/ViewHost.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/SwapChain.h"

// Scene View の子ウィンドウの下ごしらえ: 本物の子ウィンドウとスワップチェーンを、ViewHost から動かす（GPU
// を使う）。 エディタの代わりの親ウィンドウは、別のスレッドで回す（エディタの UI
// スレッドのように、メッセージを処理し続けるため。 別スレッドの親の子ウィンドウを作ると、親が処理するまで
// CreateWindowEx が戻らない）。
namespace
{
    using SDEngine::EditorLink::Envelope;

    class ParentWindowThread
    {
      public:
        ParentWindowThread()
        {
            this->thread = SDEngine::StartThread("TestParent", [this](std::stop_token stop_token) {
                auto window = SDEngine::Window::Create("parent", 640, 360, false);
                {
                    const std::lock_guard lock(this->mutex);
                    this->handle = window ? (*window)->GetHandleValue() : 0;
                    this->ready = true;
                }
                this->signal.notify_one();
                if (!window)
                {
                    return;
                }
                while (!stop_token.stop_requested() && (*window)->WaitAndPump(10))
                {
                }
            });
            std::unique_lock lock(this->mutex);
            this->signal.wait(lock, [this] { return this->ready; });
        }

        ~ParentWindowThread()
        {
            this->Close();
        }

        void Close()
        {
            this->thread.request_stop();
            if (this->thread.joinable())
            {
                this->thread.join();
            }
        }

        uint64_t GetHandle() const
        {
            return this->handle;
        }

      private:
        std::mutex mutex;
        std::condition_variable signal;
        bool ready = false;
        uint64_t handle = 0;
        std::jthread thread;
    };

    struct Fixture
    {
        Fixture()
        {
            auto created = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
            REQUIRE(created.has_value());
            this->device = std::move(*created);
            auto window = SDEngine::Window::Create("standalone", 320, 180, false);
            REQUIRE(window.has_value());
            this->standalone = std::move(*window);
            auto swap_chain = SDEngine::RenderHardwareInterface::SwapChain::Create(
                *this->device, this->standalone->GetHandle(), 320, 180);
            REQUIRE(swap_chain.has_value());
            this->fallback = std::move(*swap_chain);
            this->surface = std::make_unique<SDEngine::EditorLink::ChildWindowSurface>(*this->device, *this->fallback);
            this->host = std::make_unique<SDEngine::EditorLink::ViewHost>(
                *this->surface, [this](const Envelope& envelope) { this->sent.push_back(envelope); });
        }

        void Attach(uint32_t width, uint32_t height)
        {
            REQUIRE(this->host->HandleMessage(SDEngine::EditorLink::MakeEnvelope(
                SDEngine::EditorLink::ViewAttach{.parent_hwnd = static_cast<int64_t>(this->parent.GetHandle()),
                                                 .width = static_cast<int32_t>(width),
                                                 .height = static_cast<int32_t>(height)})));
        }

        std::vector<std::string> SentTypes() const
        {
            std::vector<std::string> types;
            for (const Envelope& envelope : this->sent)
            {
                types.push_back(envelope.type);
            }
            return types;
        }

        // 宣言の順の逆に壊れる: host、surface、スワップチェーン、device の順。
        std::unique_ptr<SDEngine::RenderHardwareInterface::Device> device;
        std::unique_ptr<SDEngine::Window> standalone;
        std::unique_ptr<SDEngine::RenderHardwareInterface::SwapChain> fallback;
        ParentWindowThread parent;
        std::unique_ptr<SDEngine::EditorLink::ChildWindowSurface> surface;
        std::unique_ptr<SDEngine::EditorLink::ViewHost> host;
        std::vector<Envelope> sent;
    };
}

TEST_CASE("ViewAttach makes a child window swap chain of the requested physical size")
{
    Fixture fixture;
    fixture.Attach(800, 600);

    CHECK(fixture.SentTypes() == std::vector<std::string>{"ViewReady"});
    CHECK(fixture.surface->IsAttached());
    const auto answer = fixture.host->AnswerQueryView();
    CHECK(answer.attached);
    CHECK(answer.width == 800);
    CHECK(answer.height == 600);
    CHECK(&fixture.surface->GetActiveSwapChain() != fixture.fallback.get());

    REQUIRE(fixture.host->HandleMessage(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::ViewDetach{})));
    CHECK_FALSE(fixture.surface->IsAttached());
    CHECK(&fixture.surface->GetActiveSwapChain() == fixture.fallback.get());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("QueryView matches 50 sizes at 100% and 150% DPI with no debug layer messages")
{
    Fixture fixture;
    fixture.Attach(800, 600);
    for (const int32_t dpi : {96, 144})
    {
        for (uint32_t index = 0; index < 50; ++index)
        {
            // パネルの大きさ（DIP）は偶数。DPI 倍率をかけた物理ピクセルが、ViewResize で届く。
            const int32_t dip_width = static_cast<int32_t>(2 * (60 + (index * 37) % 400));
            const int32_t dip_height = static_cast<int32_t>(2 * (40 + (index * 53) % 300));
            const int32_t width = dip_width * dpi / 96;
            const int32_t height = dip_height * dpi / 96;
            fixture.host->Enqueue(SDEngine::EditorLink::ViewResize{.width = width, .height = height, .dpi = dpi});
            fixture.host->BeginFrame();
            const auto answer = fixture.host->AnswerQueryView();
            REQUIRE(answer.attached);
            CHECK(answer.width == width);
            CHECK(answer.height == height);
        }
    }
    REQUIRE(fixture.device->WaitForIdle().has_value());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("a click on the child window sends ViewFocus")
{
    Fixture fixture;
    fixture.Attach(400, 300);
    fixture.sent.clear();
    HWND parent = reinterpret_cast<HWND>(static_cast<uintptr_t>(fixture.parent.GetHandle()));
    HWND child = FindWindowExW(parent, nullptr, L"SDEngine.Window", nullptr);
    REQUIRE(child != nullptr);

    SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 10));
    fixture.host->BeginFrame();

    REQUIRE_FALSE(fixture.sent.empty());
    CHECK(fixture.sent[0].type == "ViewFocus");
    const auto focus = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::ViewFocus>(fixture.sent[0]);
    CHECK(focus->focused);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("closing the parent first sends ViewLost and falls back to the standalone swap chain")
{
    Fixture fixture;
    fixture.Attach(400, 300);
    fixture.sent.clear();

    fixture.parent.Close();
    // 子ウィンドウが壊れるのは、親のスレッドの終わりと同時。IsWindow が偽になるまで少し待つ。
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (fixture.surface->IsParentAlive() && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    fixture.host->BeginFrame();

    REQUIRE(fixture.SentTypes() == std::vector<std::string>{"ViewLost"});
    CHECK(SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::ViewLost>(fixture.sent[0])->reason == "ParentLost");
    CHECK_FALSE(fixture.surface->IsAttached());
    CHECK(&fixture.surface->GetActiveSwapChain() == fixture.fallback.get());
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("attaching again to the same parent replaces the child window")
{
    Fixture fixture;
    fixture.Attach(400, 300);
    fixture.Attach(500, 350);
    CHECK(fixture.host->AnswerQueryView().width == 500);
    CHECK(fixture.host->AnswerQueryView().height == 350);
    CHECK(fixture.SentTypes() == std::vector<std::string>{"ViewReady", "ViewReady"});
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

TEST_CASE("child window surface returns the current child window")
{
    Fixture fixture;
    const HWND parent = reinterpret_cast<HWND>(static_cast<uintptr_t>(fixture.parent.GetHandle()));
    CHECK(fixture.surface->GetWindowHandle() == nullptr);

    REQUIRE(fixture.surface->Attach(fixture.parent.GetHandle(), 400, 300).has_value());
    const HWND first = FindWindowExW(parent, nullptr, nullptr, nullptr);
    REQUIRE(first != nullptr);
    CHECK(fixture.surface->GetWindowHandle() == first);

    fixture.surface->Detach();
    CHECK(fixture.surface->GetWindowHandle() == nullptr);

    REQUIRE(fixture.surface->Attach(fixture.parent.GetHandle(), 400, 300).has_value());
    const HWND second = FindWindowExW(parent, nullptr, nullptr, nullptr);
    REQUIRE(second != nullptr);
    CHECK(fixture.surface->GetWindowHandle() == second);
    CHECK(fixture.device->GetDebugMessageCount() == 0);
}

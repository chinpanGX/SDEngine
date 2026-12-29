#include "pch.h"

#include "Core/Window.h"

#include <windowsx.h>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"

namespace SDEngine
{
    namespace
    {
        constexpr const wchar_t* WINDOW_CLASS_NAME = L"SDEngine.Window";

        // 修飾キーの状態。get_modifiers があればそれ（テスト）、無ければ実際のキーボード。
        ModifierKeys ReadModifiers(const WindowEvents& events)
        {
            if (events.get_modifiers)
            {
                return events.get_modifiers();
            }
            return {.ctrl = GetKeyState(VK_CONTROL) < 0,
                    .shift = GetKeyState(VK_SHIFT) < 0,
                    .alt = GetKeyState(VK_MENU) < 0};
        }

        void PushInput(const WindowEvents& events, InputEvent event)
        {
            if (!events.on_input)
            {
                return;
            }
            const ModifierKeys keys = ReadModifiers(events);
            event.ctrl = keys.ctrl;
            event.shift = keys.shift;
            event.alt = keys.alt;
            events.on_input(event);
        }

        // 実際のマウスのボタンを押しているときだけ、マウスをキャプチャする（子ウィンドウの外へ出ても、ドラッグを続けるため）。
        // PostMessage
        // で送られた入力（テスト）では、キャプチャしない（離すメッセージが来ないと、利用者のマウスを奪うため）。
        bool IsPhysicalButtonDown(MouseButton button)
        {
            const int32_t key =
                button == MouseButton::Left ? VK_LBUTTON : (button == MouseButton::Right ? VK_RBUTTON : VK_MBUTTON);
            return GetKeyState(key) < 0;
        }

        // 子ウィンドウだけを作るスレッドには、既定の IME の窓が出来ず、日本語入力が動かない。
        // そのため、表示しない最上位の窓を、スレッドごとに 1 つ持つ。メッセージ専用の窓では足りない。
        // 数は、そのスレッドで生きている子ウィンドウの数。0 に戻ったら、同じスレッドで壊す。
        // 先に壊すと、既定の IME の窓も消える。
        thread_local HWND ime_owner_window = nullptr;
        thread_local int32_t ime_owner_users = 0;

        void AcquireImeOwner()
        {
            if (ime_owner_users++ == 0)
            {
                // WS_VISIBLE を付けない。フォーカスを取らず、タスクバーにも出さない。
                ime_owner_window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Static", L"", WS_POPUP, 0, 0,
                                                   1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
                if (ime_owner_window == nullptr)
                {
                    // 子ウィンドウは使えるので、作るのは止めない。日本語入力だけが動かない。
                    LogWarning("Window", std::format("日本語入力のための表示しない窓を作れなかった（GetLastError={}）。"
                                                     "この窓では日本語入力が動かない",
                                                     GetLastError()));
                }
            }
        }

        void ReleaseImeOwner()
        {
            if (--ime_owner_users == 0 && ime_owner_window != nullptr)
            {
                DestroyWindow(ime_owner_window);
                ime_owner_window = nullptr;
            }
        }

        // ウィンドウクラスはプロセスで 1 回だけ登録する（同じ名前の 2 回目の登録は失敗するため）。
        Result<void> RegisterWindowClass(WNDPROC procedure)
        {
            static std::once_flag once;
            static HRESULT result = S_OK;
            std::call_once(once, [procedure] {
                WNDCLASSEXW window_class = {};
                window_class.cbSize = sizeof(window_class);
                window_class.style = CS_HREDRAW | CS_VREDRAW;
                window_class.lpfnWndProc = procedure;
                window_class.hInstance = GetModuleHandleW(nullptr);
                window_class.hCursor = LoadCursorA(nullptr, IDC_ARROW);
                window_class.lpszClassName = WINDOW_CLASS_NAME;
                if (RegisterClassExW(&window_class) == 0)
                {
                    result = HRESULT_FROM_WIN32(GetLastError());
                }
            });
            if (FAILED(result))
            {
                return std::unexpected(result);
            }
            return {};
        }
    }

    Window::Window(uint32_t width, uint32_t height) : width(width), height(height)
    {
    }

    Window::~Window()
    {
        if (this->handle != nullptr)
        {
            // 破棄の途中でメッセージが来ても、消えたオブジェクトを触らないようにする。
            SetWindowLongPtrW(this->handle, GWLP_USERDATA, 0);
            DestroyWindow(this->handle);
        }
        if (this->is_child)
        {
            ReleaseImeOwner();
        }
    }

    Result<std::unique_ptr<Window>> Window::Create(std::string_view title, uint32_t width, uint32_t height,
                                                   bool visible)
    {
        Check(width > 0 && height > 0, "ウィンドウの大きさが 0");
        if (const auto registered = RegisterWindowClass(&Window::WindowProcedure); !registered)
        {
            return std::unexpected(registered.error());
        }

        // 大きさを変えられない枠にする（スワップチェーンの作り直しを、まだ作らないため）。
        constexpr DWORD STYLE = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        RECT rect = {0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        AdjustWindowRect(&rect, STYLE, FALSE);

        std::unique_ptr<Window> window(new Window(width, height));
        const std::wstring wide_title = ToWide(title);
        HWND handle = CreateWindowExW(0, WINDOW_CLASS_NAME, wide_title.c_str(), STYLE, CW_USEDEFAULT, CW_USEDEFAULT,
                                      rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                                      GetModuleHandleW(nullptr), window.get());
        if (handle == nullptr)
        {
            return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
        }
        window->handle = handle;
        WindowTextInput::DisableIme(handle);
        // エディタに埋め込むときの最上位の窓は、見せない（出たあとで隠すと、一瞬ちらつくため）。
        if (visible)
        {
            ShowWindow(handle, SW_SHOW);
        }
        return window;
    }

    Result<std::unique_ptr<Window>> Window::CreateChild(uint64_t parent_handle, uint32_t width, uint32_t height)
    {
        Check(width > 0 && height > 0, "ウィンドウの大きさが 0");
        if (const auto registered = RegisterWindowClass(&Window::WindowProcedure); !registered)
        {
            return std::unexpected(registered.error());
        }
        HWND parent = reinterpret_cast<HWND>(static_cast<uintptr_t>(parent_handle));
        if (!IsWindow(parent))
        {
            return std::unexpected(HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE));
        }

        std::unique_ptr<Window> window(new Window(width, height));
        window->is_child = true;
        AcquireImeOwner();
        // WS_CLIPSIBLINGS と WS_CLIPCHILDREN は、親や兄弟（エディタ側の窓）の上に描かないため。
        constexpr DWORD STYLE = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
        HWND handle =
            CreateWindowExW(0, WINDOW_CLASS_NAME, L"", STYLE, 0, 0, static_cast<int>(width), static_cast<int>(height),
                            parent, nullptr, GetModuleHandleW(nullptr), window.get());
        if (handle == nullptr)
        {
            return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
        }
        window->handle = handle;
        WindowTextInput::DisableIme(handle);
        return window;
    }

    bool Window::PumpMessages()
    {
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return !this->closed;
    }

    bool Window::WaitAndPump(uint32_t timeout_ms)
    {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, timeout_ms, QS_ALLINPUT);
        const bool open = this->PumpMessages();
        // 親が先に消えると、子ウィンドウもシステムが壊す。
        return open && IsWindow(this->handle);
    }

    void Window::SetChildClientSize(HWND__* handle, uint32_t width, uint32_t height)
    {
        // ASYNCWINDOWPOS
        // は、ウィンドウを持つスレッドの返事を待たない（待つと、そのスレッドが止まっているとき道連れになる）。
        SetWindowPos(handle, nullptr, 0, 0, static_cast<int>(width), static_cast<int>(height),
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_ASYNCWINDOWPOS);
    }

    void Window::SetTextInput(HWND__* handle, const TextInputRequest& request)
    {
        WindowTextInput::PostRequest(handle, request);
    }

    void Window::SetEvents(WindowEvents new_events)
    {
        this->events = std::move(new_events);
    }

    HWND__* Window::GetHandle() const noexcept
    {
        return this->handle;
    }

    uint64_t Window::GetHandleValue() const noexcept
    {
        return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(this->handle));
    }

    uint32_t Window::GetWidth() const noexcept
    {
        return this->width;
    }

    uint32_t Window::GetHeight() const noexcept
    {
        return this->height;
    }

    intptr_t __stdcall Window::WindowProcedure(HWND__* handle, uint32_t message, uintptr_t wparam, intptr_t lparam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }

        auto* window = reinterpret_cast<Window*>(GetWindowLongPtrW(handle, GWLP_USERDATA));
        if (window != nullptr && message == WM_CLOSE)
        {
            // 閉じるのは持ち主（デストラクタ）に任せ、ここでは印だけ付ける。
            // 描画のループが終わってから、スワップチェーンより後にウィンドウを壊すため。
            window->closed = true;
            return 0;
        }
        if (window != nullptr)
        {
            intptr_t result = 0;
            if (window->text_input.HandleMessage(handle, message, wparam, lparam, window->events.on_input,
                                                 window->events.read_composition, result))
            {
                return result;
            }
        }
        // 最上位の窓は、入力の受け手を設定したとき（プレイヤー）だけ、子ウィンドウと同じ入力を知らせる。
        if (window != nullptr && (window->is_child || window->events.on_input))
        {
            switch (message)
            {
            case WM_SYSCOMMAND:
                // Alt か F10 だけを押すと、既定の処理がメニューの操作に入り、次の操作までメッセージの処理から戻らない。
                // 描画が止まり、キーも届かなくなるので、渡さない。Alt+Space と Alt+F4 は lparam が 0 でないので通る。
                if ((wparam & 0xFFF0) == SC_KEYMENU && lparam == 0)
                {
                    return 0;
                }
                break;
            case WM_ERASEBKGND:
                // 描くのはスワップチェーン。背景を消すと、リサイズでちらつく。
                return 1;
            case WM_LBUTTONDOWN:
            case WM_MBUTTONDOWN:
            case WM_RBUTTONDOWN: {
                // 別プロセスの子ウィンドウは、クリックだけではキーボードフォーカスを受けない。
                SetFocus(handle);
                if (window->events.on_focus)
                {
                    window->events.on_focus(true);
                }
                const MouseButton button = message == WM_LBUTTONDOWN   ? MouseButton::Left
                                           : message == WM_RBUTTONDOWN ? MouseButton::Right
                                                                       : MouseButton::Middle;
                if (IsPhysicalButtonDown(button))
                {
                    SetCapture(handle);
                }
                PushInput(window->events, {.type = InputEventType::MouseDown,
                                           .button = button,
                                           .x = static_cast<float>(GET_X_LPARAM(lparam)),
                                           .y = static_cast<float>(GET_Y_LPARAM(lparam))});
                break;
            }
            case WM_LBUTTONUP:
            case WM_MBUTTONUP:
            case WM_RBUTTONUP: {
                const MouseButton button = message == WM_LBUTTONUP   ? MouseButton::Left
                                           : message == WM_RBUTTONUP ? MouseButton::Right
                                                                     : MouseButton::Middle;
                if (GetCapture() == handle && !IsPhysicalButtonDown(MouseButton::Left) &&
                    !IsPhysicalButtonDown(MouseButton::Right) && !IsPhysicalButtonDown(MouseButton::Middle))
                {
                    ReleaseCapture();
                }
                PushInput(window->events, {.type = InputEventType::MouseUp,
                                           .button = button,
                                           .x = static_cast<float>(GET_X_LPARAM(lparam)),
                                           .y = static_cast<float>(GET_Y_LPARAM(lparam))});
                break;
            }
            case WM_MOUSEMOVE:
                PushInput(window->events, {.type = InputEventType::MouseMove,
                                           .x = static_cast<float>(GET_X_LPARAM(lparam)),
                                           .y = static_cast<float>(GET_Y_LPARAM(lparam))});
                break;
            case WM_MOUSEWHEEL:
                PushInput(window->events, {.type = InputEventType::MouseWheel,
                                           .wheel = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) /
                                                    static_cast<float>(WHEEL_DELTA)});
                break;
            case WM_KEYUP:
            case WM_SYSKEYUP:
                PushInput(window->events, {.type = InputEventType::KeyUp, .key = static_cast<int32_t>(wparam)});
                break;
            case WM_SYSKEYDOWN:
                // 30 ビット目は、押しっぱなしの繰り返し。カメラの操作には 1 回目だけ渡す。
                // VK_PROCESSKEY は、日本語入力が取ったキー。離すときは元のキーで届くので、積むと押したまま残る。
                if ((lparam & (1 << 30)) == 0 && wparam != VK_PROCESSKEY)
                {
                    PushInput(window->events, {.type = InputEventType::KeyDown, .key = static_cast<int32_t>(wparam)});
                }
                break;
            case WM_COPYDATA:
                if (window->events.on_test_input)
                {
                    const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lparam);
                    if (data != nullptr && data->dwData == TEST_INPUT_COPYDATA_ID && data->lpData != nullptr)
                    {
                        window->events.on_test_input(
                            std::string_view(static_cast<const char*>(data->lpData), data->cbData));
                        return TRUE;
                    }
                }
                break;
            case WM_SETFOCUS:
            case WM_KILLFOCUS:
                if (window->events.on_focus)
                {
                    window->events.on_focus(message == WM_SETFOCUS);
                }
                if (message == WM_KILLFOCUS)
                {
                    // 押したままのキーとボタンを、カメラに残さない。
                    if (window->events.on_input)
                    {
                        window->events.on_input({.type = InputEventType::Reset});
                    }
                }
                break;
            case WM_KEYDOWN:
                // ショートカットかどうかは、ここでは見ない。入力として積み、EditorLink の ShortcutFilter
                // が分ける。
                // 押したままのくり返しは、別の種類で渡す。文字を入力する部品が、Backspace や矢印をくり返すため。
                if (wparam != VK_PROCESSKEY)
                {
                    PushInput(window->events,
                              {.type = (lparam & (1 << 30)) == 0 ? InputEventType::KeyDown : InputEventType::KeyRepeat,
                               .key = static_cast<int32_t>(wparam)});
                }
                break;
            default:
                break;
            }
        }
        return DefWindowProcW(handle, message, wparam, lparam);
    }
}

#include "pch.h"

#include "Core/Window.h"

#include "Core/Assert.h"
#include "Core/StringConversion.h"

namespace SDEngine
{
    namespace
    {
        constexpr const wchar_t* WINDOW_CLASS_NAME = L"SDEngine.Window";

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

    void Window::SetChildEvents(ChildWindowEvents events)
    {
        this->child_events = std::move(events);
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
        if (window != nullptr && window->is_child)
        {
            switch (message)
            {
            case WM_ERASEBKGND:
                // 描くのはスワップチェーン。背景を消すと、リサイズでちらつく。
                return 1;
            case WM_LBUTTONDOWN:
            case WM_MBUTTONDOWN:
            case WM_RBUTTONDOWN:
                // 別プロセスの子ウィンドウは、クリックだけではキーボードフォーカスを受けない。
                SetFocus(handle);
                if (window->child_events.on_focus)
                {
                    window->child_events.on_focus(true);
                }
                break;
            case WM_COPYDATA:
                if (window->child_events.on_test_input)
                {
                    const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lparam);
                    if (data != nullptr && data->dwData == TEST_INPUT_COPYDATA_ID && data->lpData != nullptr)
                    {
                        window->child_events.on_test_input(
                            std::string_view(static_cast<const char*>(data->lpData), data->cbData));
                        return TRUE;
                    }
                }
                break;
            case WM_SETFOCUS:
            case WM_KILLFOCUS:
                if (window->child_events.on_focus)
                {
                    window->child_events.on_focus(message == WM_SETFOCUS);
                }
                break;
            case WM_KEYDOWN:
                // Ctrl+Z だけの最小の転送（D-PH-17）。入力の分類は FR-EDT-07 が足す。
                if (wparam == static_cast<uintptr_t>('Z') && window->child_events.on_shortcut)
                {
                    const ModifierKeys keys = window->child_events.get_modifiers
                                                  ? window->child_events.get_modifiers()
                                                  : ModifierKeys{.ctrl = GetKeyState(VK_CONTROL) < 0,
                                                                 .shift = GetKeyState(VK_SHIFT) < 0,
                                                                 .alt = GetKeyState(VK_MENU) < 0};
                    if (keys.ctrl && !keys.shift && !keys.alt)
                    {
                        window->child_events.on_shortcut("Ctrl+Z");
                        return 0;
                    }
                }
                break;
            default:
                break;
            }
        }
        return DefWindowProcW(handle, message, wparam, lparam);
    }
}

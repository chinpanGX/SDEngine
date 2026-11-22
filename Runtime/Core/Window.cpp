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

    Result<std::unique_ptr<Window>> Window::Create(std::string_view title, uint32_t width, uint32_t height)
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
        ShowWindow(handle, SW_SHOW);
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

    HWND__* Window::GetHandle() const noexcept
    {
        return this->handle;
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
        return DefWindowProcW(handle, message, wparam, lparam);
    }
}

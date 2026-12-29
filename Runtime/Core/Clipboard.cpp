#include "pch.h"
#include "Core/Clipboard.h"

#include <cstring>

#include <Windows.h>

#include "Core/StringConversion.h"

namespace SDEngine
{
    namespace
    {
        // 閉じ忘れると、ほかのアプリがクリップボードを使えなくなる。
        class ClipboardLock
        {
          public:
            explicit ClipboardLock(HWND owner) : is_open(OpenClipboard(owner) != FALSE)
            {
            }

            ~ClipboardLock()
            {
                if (this->is_open)
                {
                    CloseClipboard();
                }
            }

            ClipboardLock(const ClipboardLock&) = delete;
            ClipboardLock& operator=(const ClipboardLock&) = delete;

            [[nodiscard]] bool IsOpen() const noexcept
            {
                return this->is_open;
            }

          private:
            bool is_open;
        };

        // 所有者が無いまま開いて空にすると、そのあとの書き込みが失敗する。
        // 描画の窓を持たない所（テストの実行など）からも書けるように、書くあいだだけの窓を作る。
        class ClipboardOwnerWindow
        {
          public:
            ClipboardOwnerWindow()
                : handle(CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr))
            {
            }

            ~ClipboardOwnerWindow()
            {
                if (this->handle != nullptr)
                {
                    DestroyWindow(this->handle);
                }
            }

            ClipboardOwnerWindow(const ClipboardOwnerWindow&) = delete;
            ClipboardOwnerWindow& operator=(const ClipboardOwnerWindow&) = delete;

            [[nodiscard]] HWND GetHandle() const noexcept
            {
                return this->handle;
            }

          private:
            HWND handle;
        };
    }

    std::string ReadClipboardText()
    {
        const ClipboardLock lock(nullptr);
        if (!lock.IsOpen())
        {
            return {};
        }
        const HANDLE handle = GetClipboardData(CF_UNICODETEXT);
        if (handle == nullptr)
        {
            return {};
        }
        const auto* wide = static_cast<const wchar_t*>(GlobalLock(handle));
        if (wide == nullptr)
        {
            return {};
        }
        std::string text = ToUtf8(wide);
        GlobalUnlock(handle);
        // Windows のアプリは、改行を \r\n で入れる。
        std::erase(text, '\r');
        return text;
    }

    bool WriteClipboardText(std::string_view text)
    {
        // Windows のアプリは、\n だけの改行を改行として扱わないことがある。
        std::string with_returns;
        with_returns.reserve(text.size());
        for (const char character : text)
        {
            if (character == '\n')
            {
                with_returns += '\r';
            }
            with_returns += character;
        }
        const std::wstring wide = ToWide(with_returns);
        const size_t byte_count = (wide.size() + 1) * sizeof(wchar_t);

        // 窓は、クリップボードを閉じたあとに壊す。そのため、先に作る。
        const ClipboardOwnerWindow owner;
        if (owner.GetHandle() == nullptr)
        {
            // 所有者が無いと、空にしたあとの書き込みが失敗して、前の中身だけを失う。
            return false;
        }
        const ClipboardLock lock(owner.GetHandle());
        if (!lock.IsOpen())
        {
            return false;
        }
        const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, byte_count);
        if (memory == nullptr)
        {
            return false;
        }
        void* destination = GlobalLock(memory);
        if (destination == nullptr)
        {
            GlobalFree(memory);
            return false;
        }
        std::memcpy(destination, wide.c_str(), byte_count);
        GlobalUnlock(memory);
        // 渡せたら、メモリはクリップボードのものになる。渡せなかったときだけ、ここで放す。
        if (EmptyClipboard() == FALSE || SetClipboardData(CF_UNICODETEXT, memory) == nullptr)
        {
            GlobalFree(memory);
            return false;
        }
        return true;
    }
}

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
            ClipboardLock() : is_open(OpenClipboard(nullptr) != FALSE)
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
    }

    std::string ReadClipboardText()
    {
        const ClipboardLock lock;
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

        const ClipboardLock lock;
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

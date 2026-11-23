#include "pch.h"

#include "EditorLink/ViewDropTarget.h"

#include <ole2.h>

#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        constexpr const wchar_t* ASSET_GUID_FORMAT_NAME = L"SDEngine.AssetGuid";

        std::optional<std::string> ReadFormat(IDataObject& data, CLIPFORMAT format)
        {
            FORMATETC request = {format, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            STGMEDIUM medium = {};
            if (FAILED(data.GetData(&request, &medium)))
            {
                return std::nullopt;
            }
            std::optional<std::string> result;
            if (medium.tymed == TYMED_HGLOBAL && medium.hGlobal != nullptr)
            {
                const auto* bytes = static_cast<const char*>(GlobalLock(medium.hGlobal));
                if (bytes != nullptr)
                {
                    const SIZE_T size = GlobalSize(medium.hGlobal);
                    // UTF-16 か 8 ビットの文字列かは、形式によって違う。ASCII の文字は、UTF-16 なら 2 バイト目が 0。
                    const bool wide = format == CF_UNICODETEXT || (size >= 2 && bytes[1] == 0);
                    if (wide)
                    {
                        const auto* characters = reinterpret_cast<const wchar_t*>(bytes);
                        const size_t length = static_cast<size_t>(size / sizeof(wchar_t));
                        result = ToUtf8(std::wstring_view(characters, wcsnlen(characters, length)));
                    }
                    else
                    {
                        result = std::string(bytes, strnlen(bytes, static_cast<size_t>(size)));
                    }
                    GlobalUnlock(medium.hGlobal);
                }
            }
            ReleaseStgMedium(&medium);
            return result;
        }

        std::optional<std::string> NormalizeGuid(std::string_view text)
        {
            std::string normalized;
            for (const char character : text)
            {
                if (character == '-' || character == '{' || character == '}' || character == ' ' || character == '\r' ||
                    character == '\n')
                {
                    continue;
                }
                normalized.push_back(character >= 'A' && character <= 'F' ? static_cast<char>(character - 'A' + 'a')
                                                                          : character);
            }
            if (!Guid::Parse(normalized))
            {
                return std::nullopt;
            }
            return normalized;
        }
    }

    struct ViewDropTarget::Target final : IDropTarget
    {
        Target(HWND__* window, DropHandler handler) : window(window), handler(std::move(handler))
        {
        }

        HRESULT __stdcall QueryInterface(REFIID id, void** object) override
        {
            if (id == IID_IUnknown || id == IID_IDropTarget)
            {
                *object = static_cast<IDropTarget*>(this);
                this->AddRef();
                return S_OK;
            }
            *object = nullptr;
            return E_NOINTERFACE;
        }

        ULONG __stdcall AddRef() override
        {
            return ++this->reference_count;
        }

        ULONG __stdcall Release() override
        {
            const ULONG remaining = --this->reference_count;
            if (remaining == 0)
            {
                delete this;
            }
            return remaining;
        }

        HRESULT __stdcall DragEnter(IDataObject* data, DWORD, POINTL, DWORD* effect) override
        {
            this->accepts = data != nullptr && ExtractGuid(*data).has_value();
            *effect = this->accepts ? DROPEFFECT_COPY : DROPEFFECT_NONE;
            return S_OK;
        }

        HRESULT __stdcall DragOver(DWORD, POINTL, DWORD* effect) override
        {
            *effect = this->accepts ? DROPEFFECT_COPY : DROPEFFECT_NONE;
            return S_OK;
        }

        HRESULT __stdcall DragLeave() override
        {
            this->accepts = false;
            return S_OK;
        }

        HRESULT __stdcall Drop(IDataObject* data, DWORD, POINTL point, DWORD* effect) override
        {
            *effect = DROPEFFECT_NONE;
            if (data != nullptr)
            {
                this->Deliver(*data, point.x, point.y);
                *effect = DROPEFFECT_COPY;
            }
            this->accepts = false;
            return S_OK;
        }

        void Deliver(IDataObject& data, int32_t screen_x, int32_t screen_y)
        {
            const auto guid = ExtractGuid(data);
            if (!guid)
            {
                LogWarning("[EditorLink] ドロップされたデータに、アセットの GUID が無い");
                return;
            }
            POINT point = {screen_x, screen_y};
            ScreenToClient(this->window, &point);
            if (this->handler)
            {
                this->handler(*guid, point.x, point.y);
            }
        }

        std::atomic<ULONG> reference_count{1};
        HWND__* window;
        DropHandler handler;
        bool accepts = false;
    };

    ViewDropTarget::ViewDropTarget(HWND__* window) : window(window)
    {
    }

    ViewDropTarget::~ViewDropTarget()
    {
        if (this->target != nullptr)
        {
            RevokeDragDrop(this->window);
            this->target->Release();
        }
    }

    Result<std::unique_ptr<ViewDropTarget>> ViewDropTarget::Register(HWND__* window, DropHandler handler)
    {
        std::unique_ptr<ViewDropTarget> drop_target(new ViewDropTarget(window));
        drop_target->target = new Target(window, std::move(handler));
        const HRESULT hr = RegisterDragDrop(window, drop_target->target);
        if (FAILED(hr))
        {
            // 登録できていないので、デストラクタが解除しないよう、参照だけ手放す。
            drop_target->target->Release();
            drop_target->target = nullptr;
            return std::unexpected(hr);
        }
        return drop_target;
    }

    std::optional<std::string> ViewDropTarget::ExtractGuid(IDataObject& data)
    {
        static const CLIPFORMAT custom_format =
            static_cast<CLIPFORMAT>(RegisterClipboardFormatW(ASSET_GUID_FORMAT_NAME));
        for (const CLIPFORMAT format :
             {custom_format, static_cast<CLIPFORMAT>(CF_UNICODETEXT), static_cast<CLIPFORMAT>(CF_TEXT)})
        {
            if (const auto text = ReadFormat(data, format))
            {
                if (const auto guid = NormalizeGuid(*text))
                {
                    return guid;
                }
            }
        }
        return std::nullopt;
    }

    void ViewDropTarget::Drop(IDataObject& data, int32_t screen_x, int32_t screen_y)
    {
        this->target->Deliver(data, screen_x, screen_y);
    }
}

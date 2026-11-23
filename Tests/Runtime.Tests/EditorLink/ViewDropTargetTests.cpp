#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <windows.h>

#include <ole2.h>

#include <doctest/doctest.h>

#include "Core/Thread.h"
#include "Core/Window.h"
#include "EditorLink/ViewDropTarget.h"

// FR-SV-01 の ViewDropTarget。OLE の操作は使わず、GUID の文字列を入れた IDataObject を作り、Drop を直接呼ぶ。
// 実際のドラッグは最後の人の確認（L3）で見る。
namespace
{
    // 1 つの形式だけを持つ IDataObject。
    class TextDataObject final : public IDataObject
    {
      public:
        TextDataObject(CLIPFORMAT format, std::wstring wide_text) : format(format), wide_text(std::move(wide_text))
        {
        }

        TextDataObject(CLIPFORMAT format, std::string narrow_text) : format(format), narrow_text(std::move(narrow_text))
        {
        }

        HRESULT __stdcall QueryInterface(REFIID id, void** object) override
        {
            if (id == IID_IUnknown || id == IID_IDataObject)
            {
                *object = static_cast<IDataObject*>(this);
                return S_OK;
            }
            *object = nullptr;
            return E_NOINTERFACE;
        }

        ULONG __stdcall AddRef() override
        {
            return 2;
        }

        ULONG __stdcall Release() override
        {
            return 1;
        }

        HRESULT __stdcall GetData(FORMATETC* request, STGMEDIUM* medium) override
        {
            if (request->cfFormat != this->format)
            {
                return DV_E_FORMATETC;
            }
            const bool wide = this->narrow_text.empty();
            const SIZE_T size = wide ? (this->wide_text.size() + 1) * sizeof(wchar_t) : this->narrow_text.size() + 1;
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
            void* destination = GlobalLock(memory);
            if (wide)
            {
                memcpy(destination, this->wide_text.c_str(), size);
            }
            else
            {
                memcpy(destination, this->narrow_text.c_str(), size);
            }
            GlobalUnlock(memory);
            medium->tymed = TYMED_HGLOBAL;
            medium->hGlobal = memory;
            medium->pUnkForRelease = nullptr;
            return S_OK;
        }

        HRESULT __stdcall GetDataHere(FORMATETC*, STGMEDIUM*) override
        {
            return E_NOTIMPL;
        }

        HRESULT __stdcall QueryGetData(FORMATETC* request) override
        {
            return request->cfFormat == this->format ? S_OK : DV_E_FORMATETC;
        }

        HRESULT __stdcall GetCanonicalFormatEtc(FORMATETC*, FORMATETC*) override
        {
            return E_NOTIMPL;
        }

        HRESULT __stdcall SetData(FORMATETC*, STGMEDIUM*, BOOL) override
        {
            return E_NOTIMPL;
        }

        HRESULT __stdcall EnumFormatEtc(DWORD, IEnumFORMATETC**) override
        {
            return E_NOTIMPL;
        }

        HRESULT __stdcall DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override
        {
            return E_NOTIMPL;
        }

        HRESULT __stdcall DUnadvise(DWORD) override
        {
            return E_NOTIMPL;
        }

        HRESULT __stdcall EnumDAdvise(IEnumSTATDATA**) override
        {
            return E_NOTIMPL;
        }

      private:
        CLIPFORMAT format;
        std::wstring wide_text;
        std::string narrow_text;
    };

    struct Dropped
    {
        std::string guid;
        int32_t x = -1;
        int32_t y = -1;
    };

    // OLE のドロップ先は STA のスレッドでしか登録できない（テストの本体のスレッドは MTA）。親と子を作って登録し、Drop
    // を呼ぶまでを、 STA のスレッド 1 本の中で行い、届いたものを返す。
    std::optional<Dropped> DropOnChildWindow(IDataObject& data, int32_t client_x, int32_t client_y)
    {
        std::optional<Dropped> dropped;
        bool registered = false;
        std::jthread thread = SDEngine::StartThread("TestSta", [&](std::stop_token) {
            if (FAILED(OleInitialize(nullptr)))
            {
                return;
            }
            {
                auto parent = SDEngine::Window::Create("parent", 640, 360, false);
                auto child = parent ? SDEngine::Window::CreateChild((*parent)->GetHandleValue(), 320, 180)
                                    : std::unexpected(parent.error());
                if (child)
                {
                    auto target = SDEngine::EditorLink::ViewDropTarget::Register(
                        (*child)->GetHandle(), [&dropped](std::string_view guid, int32_t x, int32_t y) {
                            dropped = Dropped{std::string(guid), x, y};
                        });
                    if (target)
                    {
                        registered = true;
                        POINT origin = {0, 0};
                        ClientToScreen((*child)->GetHandle(), &origin);
                        (*target)->Drop(data, origin.x + client_x, origin.y + client_y);
                    }
                }
            }
            OleUninitialize();
        });
        thread.join();
        REQUIRE(registered);
        return dropped;
    }
}
TEST_CASE("a Unicode text drop sends the asset GUID with the pixel position in the child window")
{
    TextDataObject data(CF_UNICODETEXT, std::wstring(L"0123456789abcdef0123456789abcdef"));
    const auto dropped = DropOnChildWindow(data, 40, 25);

    REQUIRE(dropped.has_value());
    CHECK(dropped->guid == "0123456789abcdef0123456789abcdef");
    CHECK(dropped->x == 40);
    CHECK(dropped->y == 25);
}

TEST_CASE("a GUID written with hyphens and capital letters is normalised")
{
    TextDataObject data(CF_UNICODETEXT, std::wstring(L"{01234567-89AB-CDEF-0123-456789ABCDEF}"));
    const auto dropped = DropOnChildWindow(data, 0, 0);
    REQUIRE(dropped.has_value());
    CHECK(dropped->guid == "0123456789abcdef0123456789abcdef");
}

TEST_CASE("the custom SDEngine.AssetGuid format is read as 8 bit text")
{
    const auto format = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"SDEngine.AssetGuid"));
    TextDataObject data(format, std::string("0123456789abcdef0123456789abcdef"));
    const auto dropped = DropOnChildWindow(data, 0, 0);
    REQUIRE(dropped.has_value());
    CHECK(dropped->guid == "0123456789abcdef0123456789abcdef");
}

TEST_CASE("text that is not a GUID is not delivered")
{
    TextDataObject data(CF_UNICODETEXT, std::wstring(L"hello"));
    CHECK_FALSE(DropOnChildWindow(data, 0, 0).has_value());
    CHECK_FALSE(SDEngine::EditorLink::ViewDropTarget::ExtractGuid(data).has_value());
}

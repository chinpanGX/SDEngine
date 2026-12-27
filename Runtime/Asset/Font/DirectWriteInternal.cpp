#include "pch.h"
#include "Asset/Font/DirectWriteInternal.h"

#pragma comment(lib, "dwrite.lib")

namespace SDEngine::Asset
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        struct DirectWriteState
        {
            ComPtr<IDWriteFactory5> factory;
            ComPtr<IDWriteInMemoryFontFileLoader> loader;
            HRESULT result = E_FAIL;
        };

        DirectWriteState CreateState()
        {
            DirectWriteState state;
            // ISOLATED にする。PC のフォントの控えを、ほかのプロセスと共有しないため。
            state.result = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory5),
                                               reinterpret_cast<IUnknown**>(state.factory.GetAddressOf()));
            if (FAILED(state.result))
            {
                return state;
            }
            state.result = state.factory->CreateInMemoryFontFileLoader(&state.loader);
            if (FAILED(state.result))
            {
                return state;
            }
            // 登録は外さない。IDWriteFontFile は、ローダーが登録されているあいだだけ使えるため。
            state.result = state.factory->RegisterFontFileLoader(state.loader.Get());
            return state;
        }

        const DirectWriteState& GetState()
        {
            static const DirectWriteState state = CreateState();
            return state;
        }
    }

    Result<IDWriteFactory5*> GetDirectWriteFactory()
    {
        const DirectWriteState& state = GetState();
        if (FAILED(state.result))
        {
            return std::unexpected(state.result);
        }
        return state.factory.Get();
    }

    Result<ComPtr<IDWriteFontFile>> CreateMemoryFontFile(std::span<const uint8_t> bytes)
    {
        const DirectWriteState& state = GetState();
        if (FAILED(state.result))
        {
            return std::unexpected(state.result);
        }
        ComPtr<IDWriteFontFile> file;
        // ownerObject を nullptr にして、DirectWrite に中身を写させる。呼び出し側の bytes の寿命に縛られない。
        const HRESULT result = state.loader->CreateInMemoryFontFileReference(
            state.factory.Get(), bytes.data(), static_cast<UINT32>(bytes.size()), nullptr, &file);
        if (FAILED(result))
        {
            return std::unexpected(result);
        }
        return file;
    }
}

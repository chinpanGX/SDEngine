#include "pch.h"

#include "Asset/ImageFile.h"

#include <DirectXTex.h>
#include <wincodec.h>

namespace SDEngine::Asset
{
    Result<void> SaveImagePng(const std::filesystem::path& path, std::span<const uint8_t> pixels, uint32_t width,
                              uint32_t height)
    {
        const uint64_t row_pitch = static_cast<uint64_t>(width) * 4;
        if (width == 0 || height == 0 || pixels.size() / height != row_pitch || pixels.size() % height != 0)
        {
            return std::unexpected(E_INVALIDARG);
        }
        // 呼び出し元が STA で初期化済みの場合も、そのアパートメントで WIC を使える。
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(init) && init != RPC_E_CHANGED_MODE)
        {
            return std::unexpected(init);
        }
        // DirectXTex の Image は読み取り用にも可変ポインタを要求する。
        const DirectX::Image image{width,     height,        DXGI_FORMAT_R8G8B8A8_UNORM,
                                   row_pitch, pixels.size(), const_cast<uint8_t*>(pixels.data())};
        // 書き出す画素の形式は指定しない。PNG のエンコーダが RGBA を BGRA に変えると、指定した形式との違いで
        // DirectXTex が E_FAIL を返すため。指定しなければ DirectXTex が変換する。
        const HRESULT hr =
            DirectX::SaveToWICFile(image, DirectX::WIC_FLAGS_NONE, GUID_ContainerFormatPng, path.c_str());
        if (SUCCEEDED(init))
        {
            CoUninitialize();
        }
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }
}

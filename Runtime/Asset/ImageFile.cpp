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

    Result<LoadedImage> LoadImagePng(const std::filesystem::path& path)
    {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(init) && init != RPC_E_CHANGED_MODE)
        {
            return std::unexpected(init);
        }
        DirectX::ScratchImage loaded;
        // PNG の sRGB の印を無視する。印に従うと、RGBA8 にそろえるときにリニアへ変換され、書かれた値と違う画素になる。
        HRESULT hr = DirectX::LoadFromWICFile(path.c_str(), DirectX::WIC_FLAGS_IGNORE_SRGB, nullptr, loaded);
        DirectX::ScratchImage converted;
        if (SUCCEEDED(hr) && loaded.GetMetadata().format != DXGI_FORMAT_R8G8B8A8_UNORM)
        {
            // PNG の形式（8 ビットの RGB、16 ビットなど）を、比べる形（RGBA8）にそろえる。
            hr = DirectX::Convert(loaded.GetImages(), loaded.GetImageCount(), loaded.GetMetadata(),
                                  DXGI_FORMAT_R8G8B8A8_UNORM, DirectX::TEX_FILTER_DEFAULT,
                                  DirectX::TEX_THRESHOLD_DEFAULT, converted);
        }
        else if (SUCCEEDED(hr))
        {
            converted = std::move(loaded);
        }
        if (SUCCEEDED(init))
        {
            CoUninitialize();
        }
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }

        const DirectX::Image* image = converted.GetImage(0, 0, 0);
        if (image == nullptr)
        {
            return std::unexpected(E_FAIL);
        }
        LoadedImage result;
        result.width = static_cast<uint32_t>(image->width);
        result.height = static_cast<uint32_t>(image->height);
        const uint64_t row_bytes = static_cast<uint64_t>(result.width) * 4;
        result.pixels.resize(row_bytes * result.height);
        for (uint32_t y = 0; y < result.height; ++y)
        {
            std::copy_n(image->pixels + static_cast<uint64_t>(y) * image->rowPitch, row_bytes,
                        result.pixels.begin() + static_cast<std::ptrdiff_t>(y * row_bytes));
        }
        return result;
    }
}

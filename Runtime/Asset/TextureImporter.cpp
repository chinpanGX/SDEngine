#include "pch.h"

#include "Asset/TextureImporter.h"

#include "Core/StringConversion.h"

namespace SDEngine::Asset
{
    namespace
    {
        bool HasDdsExtension(std::string_view path)
        {
            constexpr std::string_view EXTENSION = ".dds";
            if (path.size() < EXTENSION.size())
            {
                return false;
            }
            const std::string_view tail = path.substr(path.size() - EXTENSION.size());
            return std::ranges::equal(tail, EXTENSION,
                                      [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
        }

        // 読んだ画素を RGBA8 にそろえる。sRGB かどうかは、画素の値を変えないよう元の形式のまま引き継ぐ。
        HRESULT ConvertToRgba8(DirectX::ScratchImage& loaded, DirectX::ScratchImage& converted)
        {
            DirectX::ScratchImage decompressed;
            const DirectX::TexMetadata& metadata = loaded.GetMetadata();
            const DXGI_FORMAT target =
                DirectX::IsSRGB(metadata.format) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
            if (metadata.format == target)
            {
                converted = std::move(loaded);
                return S_OK;
            }
            const DirectX::ScratchImage* source = &loaded;
            if (DirectX::IsCompressed(metadata.format))
            {
                const HRESULT hr = DirectX::Decompress(loaded.GetImages(), loaded.GetImageCount(), metadata,
                                                       DXGI_FORMAT_UNKNOWN, decompressed);
                if (FAILED(hr))
                {
                    return hr;
                }
                source = &decompressed;
                if (decompressed.GetMetadata().format == target)
                {
                    converted = std::move(decompressed);
                    return S_OK;
                }
            }
            return DirectX::Convert(source->GetImages(), source->GetImageCount(), source->GetMetadata(), target,
                                    DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, converted);
        }

        Result<TextureImage> CopyImage(const DirectX::ScratchImage& image, ColorSpace color_space)
        {
            const DirectX::TexMetadata& metadata = image.GetMetadata();
            if (metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || metadata.arraySize != 1 ||
                metadata.IsCubemap())
            {
                return std::unexpected(E_NOTIMPL);
            }
            TextureImage result;
            result.format = color_space == ColorSpace::Srgb ? TextureFormat::Rgba8UnormSrgb : TextureFormat::Rgba8Unorm;
            result.width = static_cast<uint32_t>(metadata.width);
            result.height = static_cast<uint32_t>(metadata.height);
            result.mips.reserve(metadata.mipLevels);
            for (uint32_t mip = 0; mip < metadata.mipLevels; ++mip)
            {
                const DirectX::Image* level = image.GetImage(mip, 0, 0);
                if (level == nullptr)
                {
                    return std::unexpected(E_FAIL);
                }
                TextureMip copied;
                copied.width = static_cast<uint32_t>(level->width);
                copied.height = static_cast<uint32_t>(level->height);
                const uint64_t row_bytes = static_cast<uint64_t>(copied.width) * 4;
                copied.pixels.resize(row_bytes * copied.height);
                for (uint32_t y = 0; y < copied.height; ++y)
                {
                    std::copy_n(level->pixels + static_cast<uint64_t>(y) * level->rowPitch, row_bytes,
                                copied.pixels.begin() + static_cast<std::ptrdiff_t>(y * row_bytes));
                }
                result.mips.push_back(std::move(copied));
            }
            return result;
        }

        // 読み込みの結果（hr と loaded）を RGBA8 の画素にして返す。
        Result<TextureImage> FinishImport(HRESULT hr, DirectX::ScratchImage& loaded, ColorSpace color_space)
        {
            DirectX::ScratchImage converted;
            if (SUCCEEDED(hr))
            {
                hr = ConvertToRgba8(loaded, converted);
            }
            if (FAILED(hr))
            {
                return std::unexpected(hr);
            }
            return CopyImage(converted, color_space);
        }
    }

    Result<TextureImage> ImportTexture(std::string_view path, ColorSpace color_space)
    {
        const std::wstring wide_path = ToWide(path);
        DirectX::ScratchImage loaded;
        HRESULT hr = HasDdsExtension(path)
                         ? DirectX::LoadFromDDSFile(wide_path.c_str(), DirectX::DDS_FLAGS_NONE, nullptr, loaded)
                         : DirectX::LoadFromWICFile(wide_path.c_str(), DirectX::WIC_FLAGS_NONE, nullptr, loaded);
        return FinishImport(hr, loaded, color_space);
    }

    Result<TextureSize> ReadTextureSize(std::string_view path)
    {
        const std::wstring wide_path = ToWide(path);
        DirectX::TexMetadata metadata{};
        const HRESULT hr = HasDdsExtension(path)
                               ? DirectX::GetMetadataFromDDSFile(wide_path.c_str(), DirectX::DDS_FLAGS_NONE, metadata)
                               : DirectX::GetMetadataFromWICFile(wide_path.c_str(), DirectX::WIC_FLAGS_NONE, metadata);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return TextureSize{static_cast<uint32_t>(metadata.width), static_cast<uint32_t>(metadata.height)};
    }

    Result<TextureImage> ImportTextureFromMemory(std::span<const std::byte> data, ColorSpace color_space)
    {
        constexpr std::string_view DDS_MAGIC = "DDS ";
        DirectX::ScratchImage loaded;
        HRESULT hr = S_OK;
        if (data.empty() || data.size() > UINT32_MAX)
        {
            hr = E_INVALIDARG;
        }
        else if (data.size() >= DDS_MAGIC.size() && std::memcmp(data.data(), DDS_MAGIC.data(), DDS_MAGIC.size()) == 0)
        {
            hr = DirectX::LoadFromDDSMemory(data.data(), data.size(), DirectX::DDS_FLAGS_NONE, nullptr, loaded);
        }
        else
        {
            hr = DirectX::LoadFromWICMemory(data.data(), data.size(), DirectX::WIC_FLAGS_NONE, nullptr, loaded);
        }
        return FinishImport(hr, loaded, color_space);
    }
}

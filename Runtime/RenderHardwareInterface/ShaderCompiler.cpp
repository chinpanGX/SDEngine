#include "pch.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

#include <dxcapi.h>
#include <fstream>
#include <iterator>
#include "Core/StringConversion.h"

namespace SDEngine::RenderHardwareInterface
{
    Result<std::filesystem::path> GetShaderDirectory()
    {
        std::wstring path(260, L'\0');
        for (;;)
        {
            const DWORD size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (size == 0)
            {
                return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
            }
            if (size < path.size())
            {
                path.resize(size);
                return std::filesystem::path(path).parent_path() / "Shaders";
            }
            path.resize(path.size() * 2);
        }
    }

    Result<ShaderBinary, ShaderError> ShaderCompiler::Compile(const std::filesystem::path& path,
                                                              std::string_view entry_point, ShaderStage stage)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return std::unexpected(
                ShaderError{"シェーダファイルを開けません", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)});
        }
        const std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        return this->CompileSource(source, entry_point, stage);
    }

    Result<ShaderBinary, ShaderError> ShaderCompiler::CompileSource(std::string_view source,
                                                                    std::string_view entry_point, ShaderStage stage)
    {
        Microsoft::WRL::ComPtr<IDxcUtils> utils;
        HRESULT hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils));
        if (FAILED(hr))
            return std::unexpected(ShaderError{"DXC の初期化に失敗しました", hr});
        Microsoft::WRL::ComPtr<IDxcCompiler3> compiler;
        hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler));
        if (FAILED(hr))
            return std::unexpected(ShaderError{"DXC の初期化に失敗しました", hr});
        const auto entry = SDEngine::ToWide(entry_point);
        const wchar_t* arguments[] = {L"-E", entry.c_str(), L"-T",
                                      stage == ShaderStage::Vertex ? L"vs_6_6" : L"ps_6_6"};
        const DxcBuffer buffer{source.data(), source.size(), DXC_CP_UTF8};
        Microsoft::WRL::ComPtr<IDxcResult> result;
        hr = compiler->Compile(&buffer, arguments, _countof(arguments), nullptr, IID_PPV_ARGS(&result));
        if (FAILED(hr))
            return std::unexpected(ShaderError{"シェーダのコンパイルに失敗しました", hr});
        HRESULT status = E_FAIL;
        hr = result->GetStatus(&status);
        if (FAILED(hr))
            return std::unexpected(ShaderError{"コンパイル結果を取得できません", hr});
        if (FAILED(status))
        {
            Microsoft::WRL::ComPtr<IDxcBlobUtf8> errors;
            hr = result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
            if (FAILED(hr))
                return std::unexpected(ShaderError{"コンパイルエラーを取得できません", hr});
            return std::unexpected(
                ShaderError{std::string(errors->GetStringPointer(), errors->GetStringLength()), status});
        }
        Microsoft::WRL::ComPtr<IDxcBlob> object;
        hr = result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
        if (FAILED(hr))
            return std::unexpected(ShaderError{"シェーダを取得できません", hr});
        const auto* bytes = static_cast<const uint8_t*>(object->GetBufferPointer());
        return ShaderBinary{std::vector<uint8_t>(bytes, bytes + object->GetBufferSize())};
    }
}

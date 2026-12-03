#include "pch.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

#include <dxcapi.h>
#include <fstream>
#include <iterator>
#include <wrl/implements.h>
#include "Core/Log.h"
#include "Core/StringConversion.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        // #include を自分で読み、読んだファイルを記録する。DXC の既定の処理は、何を読んだかを教えてくれないため。
        class ShaderIncludeHandler final
            : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                  IDxcIncludeHandler>
        {
          public:
            HRESULT RuntimeClassInitialize(IDxcUtils* dxc_utils, std::filesystem::path include_base_directory)
            {
                this->utils = dxc_utils;
                this->base_directory = std::move(include_base_directory);
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR filename, IDxcBlob** include_source) override
            {
                std::filesystem::path path(filename);
                std::error_code error;
                if (path.is_relative())
                {
                    path = this->base_directory / path;
                }
                path = std::filesystem::weakly_canonical(path, error);
                Microsoft::WRL::ComPtr<IDxcBlobEncoding> encoding;
                const HRESULT hr = this->utils->LoadFile(path.c_str(), nullptr, &encoding);
                if (FAILED(hr))
                {
                    return hr;
                }
                std::string recorded = SDEngine::ToUtf8(path.native());
                if (std::ranges::find(this->included, recorded) == this->included.end())
                {
                    this->included.push_back(std::move(recorded));
                }
                return encoding.CopyTo(include_source);
            }

            std::vector<std::string> TakeIncluded()
            {
                return std::move(this->included);
            }

          private:
            IDxcUtils* utils = nullptr;
            std::filesystem::path base_directory;
            std::vector<std::string> included;
        };
    }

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
        return this->CompileSource(source, entry_point, stage, path);
    }

    Result<ShaderBinary, ShaderError> ShaderCompiler::CompileSource(std::string_view source,
                                                                    std::string_view entry_point, ShaderStage stage,
                                                                    const std::filesystem::path& source_path_argument)
    {
        // 相対パスのままだと、DXC が渡す相対の #include 名の前にフォルダが二重に付くため、先に絶対パスにする。
        std::filesystem::path source_path = source_path_argument;
        if (!source_path.empty())
        {
            std::error_code absolute_error;
            const auto absolute_path = std::filesystem::absolute(source_path, absolute_error);
            if (!absolute_error)
            {
                source_path = absolute_path;
            }
        }
        Microsoft::WRL::ComPtr<IDxcUtils> utils;
        HRESULT hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils));
        if (FAILED(hr))
            return std::unexpected(ShaderError{"DXC の初期化に失敗しました", hr});
        Microsoft::WRL::ComPtr<IDxcCompiler3> compiler;
        hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler));
        if (FAILED(hr))
            return std::unexpected(ShaderError{"DXC の初期化に失敗しました", hr});
        const auto entry = SDEngine::ToWide(entry_point);
        const wchar_t* const target = stage == ShaderStage::Vertex          ? L"vs_6_6"
                                      : stage == ShaderStage::Pixel         ? L"ps_6_6"
                                      : stage == ShaderStage::RayGeneration ? L"lib_6_9"
                                                                            : L"cs_6_6";
        std::vector<const wchar_t*> arguments = {L"-E", entry.c_str(), L"-T", target};
        // ファイル名を引数に渡すと、DXC のエラーの文が「ファイル名:行:列」の形になる。
        const std::wstring source_name = source_path.empty() ? std::wstring() : source_path.wstring();
        const std::wstring include_directory =
            source_path.empty() ? std::wstring() : source_path.parent_path().wstring();
        if (!source_path.empty())
        {
            arguments.push_back(L"-I");
            arguments.push_back(include_directory.c_str());
            arguments.push_back(source_name.c_str());
        }
        Microsoft::WRL::ComPtr<ShaderIncludeHandler> include_handler;
        hr = Microsoft::WRL::MakeAndInitialize<ShaderIncludeHandler>(&include_handler, utils.Get(),
                                                                     source_path.parent_path());
        if (FAILED(hr))
            return std::unexpected(ShaderError{"DXC の初期化に失敗しました", hr});
        const DxcBuffer buffer{source.data(), source.size(), DXC_CP_UTF8};
        Microsoft::WRL::ComPtr<IDxcResult> result;
        hr = compiler->Compile(&buffer, arguments.data(), static_cast<UINT32>(arguments.size()), include_handler.Get(),
                               IID_PPV_ARGS(&result));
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
            std::string message(errors->GetStringPointer(), errors->GetStringLength());
            // Console に出すため、カテゴリ Shader とシェーダのファイルを asset に入れて書く。
            LogEntry log_entry;
            log_entry.level = LogLevel::Error;
            log_entry.category = "Shader";
            log_entry.message = message;
            log_entry.asset = source_path.empty() ? std::string() : SDEngine::ToUtf8(source_path.native());
            WriteLog(std::move(log_entry));
            return std::unexpected(ShaderError{std::move(message), status});
        }
        Microsoft::WRL::ComPtr<IDxcBlob> object;
        hr = result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
        if (FAILED(hr))
            return std::unexpected(ShaderError{"シェーダを取得できません", hr});
        const auto* bytes = static_cast<const uint8_t*>(object->GetBufferPointer());
        return ShaderBinary{std::vector<uint8_t>(bytes, bytes + object->GetBufferSize()),
                            include_handler->TakeIncluded()};
    }
}

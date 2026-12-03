#include "Runtime/App/PrintEnvironment.h"

#include <cstdint>
#include <cstdio>
#include <format>
#include <string>

#include <windows.h>

#include "Core/Log.h"
#include "RenderHardwareInterface/Device.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/ExitCodes.h"

namespace SDEngine::App
{
    namespace
    {
        // OS のビルド番号。GetVersionEx はマニフェストしだいで古い版を返すので、ntdll の RtlGetVersion を使う。
        uint32_t QueryOsBuildNumber()
        {
            using RtlGetVersionFunction = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
            const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
            const auto rtl_get_version =
                ntdll != nullptr ? reinterpret_cast<RtlGetVersionFunction>(GetProcAddress(ntdll, "RtlGetVersion"))
                                 : nullptr;
            RTL_OSVERSIONINFOW version = {.dwOSVersionInfoSize = sizeof(RTL_OSVERSIONINFOW)};
            if (rtl_get_version == nullptr || rtl_get_version(&version) != 0)
            {
                return 0;
            }
            return version.dwBuildNumber;
        }
    } // namespace

    int32_t PrintEnvironment()
    {
        // 環境を見るだけなので Debug Layer は付けない。
        auto device = RenderHardwareInterface::Device::Create({});
        if (!device)
        {
            LogError(std::format("D3D12 のデバイスを作れない: {}", DescribeHresult(device.error())));
            return ExitCode::FAIL;
        }
        // RaytracingTier は 10 が 1.0、11 が 1.1、12 が 1.2 なので、10 で割って「1.2」の形にする（RunTests.bat
        // が読む）。
        const auto tier = static_cast<uint32_t>((*device)->GetRaytracingTier());
        const std::string lines =
            std::format("os_build={}\nadapter={}\ndriver={}\nraytracing_tier={}.{}\nshader_execution_reordering={}\n",
                        QueryOsBuildNumber(), (*device)->GetAdapterName(), (*device)->GetDriverVersion(), tier / 10,
                        tier % 10, ToString((*device)->GetShaderExecutionReorderingSupport()));
        std::fputs(lines.c_str(), stdout);
        std::fflush(stdout);
        return ExitCode::PASS;
    }
} // namespace SDEngine::App

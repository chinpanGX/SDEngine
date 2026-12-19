#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <windows.h>

#include "Core/Result.h"
#include "EditorLink/EditorSession.h"
#include "RenderHardwareInterface/Device.h"
#include "Runtime/CommandLine.h"
#include "Scene/SystemRunner.h"

namespace SDEngine::App
{
    std::string DescribeHresult(HRESULT hr);
    // 終わるときに、確保中の GPU メモリとプライベートバイト数をログに残す。
    void LogMemoryUsage(RenderHardwareInterface::Device& device);
    Result<std::filesystem::path> ResolveShaderDirectory(const CommandLineOptions& options);
    bool WriteBinaryFile(const std::filesystem::path& path, const std::string& content);
    void ReportProgress(EditorLink::EditorSession* editor, std::string_view stage, int32_t percent);
    void LogExecutionOrder(const Scene::SystemRunner& runner);
    // Runtime.exe のあるフォルダ。取れなければ空。
    std::filesystem::path GetExecutableDirectory();
    std::optional<std::filesystem::path> FindProjectDirectory(const CommandLineOptions& options);
    std::filesystem::path GetCapturesDirectory(const CommandLineOptions& options);
} // namespace SDEngine::App

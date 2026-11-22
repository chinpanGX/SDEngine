#include "Runtime/CommandLine.h"

#include <charconv>
#include <format>

namespace SDEngine
{
    namespace
    {
        std::optional<std::string_view> TakeValue(std::span<const std::string_view> arguments, uint32_t& index)
        {
            if (index + 1 >= arguments.size())
            {
                return std::nullopt;
            }
            ++index;
            return arguments[index];
        }
    }

    Result<CommandLineOptions, std::string> ParseCommandLine(std::span<const std::string_view> arguments)
    {
        CommandLineOptions options;
        for (uint32_t index = 0; index < arguments.size(); ++index)
        {
            const std::string_view argument = arguments[index];
            if (argument == "--debug-layer")
            {
                options.debug_layer = true;
            }
            else if (argument == "--gpu-validation")
            {
                options.gpu_validation = true;
            }
            else if (argument == "--frames" || argument == "--scene" || argument == "--capture" ||
                     argument == "--compare" || argument == "--shader-dir")
            {
                const auto value = TakeValue(arguments, index);
                if (!value)
                {
                    return std::unexpected(std::format("{} に値が無い", argument));
                }
                if (argument == "--frames")
                {
                    const auto [end, error] =
                        std::from_chars(value->data(), value->data() + value->size(), options.frame_count);
                    if (error != std::errc() || end != value->data() + value->size())
                    {
                        return std::unexpected(std::format("--frames の値が数でない: {}", *value));
                    }
                }
                else if (argument == "--scene")
                {
                    options.scene = std::string(*value);
                }
                else if (argument == "--shader-dir")
                {
                    options.shader_dir = std::filesystem::path(*value);
                }
                else if (argument == "--capture")
                {
                    options.capture_path = std::filesystem::path(*value);
                }
                else
                {
                    options.compare_path = std::filesystem::path(*value);
                }
            }
            else
            {
                return std::unexpected(std::format("知らない引数: {}", argument));
            }
        }

        if ((options.capture_path || options.compare_path) && !options.scene)
        {
            return std::unexpected("--capture と --compare は --scene と一緒に使う");
        }
        if (options.capture_path && options.compare_path)
        {
            return std::unexpected("--capture と --compare は一緒に使えない");
        }
        return options;
    }
}

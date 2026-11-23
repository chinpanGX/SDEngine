#include "Runtime/CommandLine.h"

#include <charconv>
#include <format>

#include "EditorLink/FaultInjector.h"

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

        bool ParseNumber(std::string_view text, uint32_t& number)
        {
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
            return error == std::errc() && end == text.data() + text.size();
        }

        // 幅も高さも 1 以上にする（0 の描画先は作れないため）。
        std::optional<Resolution> ParseResolution(std::string_view text)
        {
            const auto separator = text.find('x');
            Resolution resolution;
            if (separator == std::string_view::npos || !ParseNumber(text.substr(0, separator), resolution.width) ||
                !ParseNumber(text.substr(separator + 1), resolution.height) || resolution.width == 0 ||
                resolution.height == 0)
            {
                return std::nullopt;
            }
            return resolution;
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
            else if (argument == "--pix")
            {
                options.pix = true;
            }
            else if (argument == "--pix-capture")
            {
                options.pix_capture = true;
            }
            else if (argument == "--null-render")
            {
                options.null_render = true;
            }
            else if (argument == "--no-embed")
            {
                options.no_embed = true;
            }
            else if (argument == "--test-mode")
            {
                options.test_mode = true;
            }
            else if (argument == "--editor-overlay")
            {
                options.editor_overlay = true;
                // 値は省ける。あれば、`,` 区切りの GUID（選択アウトラインを描くエンティティ）。
                if (index + 1 < arguments.size() && !arguments[index + 1].starts_with("--"))
                {
                    ++index;
                    std::string_view rest = arguments[index];
                    while (!rest.empty())
                    {
                        const auto separator = rest.find(',');
                        const std::string_view text = rest.substr(0, separator);
                        const auto guid = Guid::Parse(text);
                        if (!guid)
                        {
                            return std::unexpected(std::format("--editor-overlay の値が GUID の並びでない: {}", text));
                        }
                        options.overlay_selection.push_back(*guid);
                        rest = separator == std::string_view::npos ? std::string_view() : rest.substr(separator + 1);
                    }
                }
            }
            else if (argument == "--no-exit-on-disconnect")
            {
                options.no_exit_on_disconnect = true;
            }
            else if (argument == "--frames" || argument == "--scene" || argument == "--capture" ||
                     argument == "--compare" || argument == "--shader-dir" || argument == "--emit-protocol" ||
                     argument == "--editor" || argument == "--session" || argument == "--editor-pid" ||
                     argument == "--connect-retry" || argument == "--init-delay-ms" || argument == "--data-dir" ||
                     argument == "--gltf" || argument == "--project-dir" || argument == "--fault" ||
                     argument == "--pass-timings" || argument == "--resolution" || argument == "--scene-file" ||
                     argument == "--measure-latency" || argument == "--asset-root" || argument == "--draw-mode" ||
                     argument == "--debug-view")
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
                else if (argument == "--scene-file")
                {
                    options.scene_file = std::filesystem::path(*value);
                }
                else if (argument == "--shader-dir")
                {
                    options.shader_dir = std::filesystem::path(*value);
                }
                else if (argument == "--data-dir")
                {
                    options.data_dir = std::filesystem::path(*value);
                }
                else if (argument == "--asset-root")
                {
                    options.asset_roots.emplace_back(*value);
                }
                else if (argument == "--project-dir")
                {
                    options.project_dir = std::filesystem::path(*value);
                }
                else if (argument == "--fault")
                {
                    constexpr std::string_view CORRUPT_PREFIX = "corrupt=";
                    if (!value->starts_with(CORRUPT_PREFIX) ||
                        !EditorLink::FaultInjector::ParseCorrupt(value->substr(CORRUPT_PREFIX.size())))
                    {
                        return std::unexpected(
                            std::format("--fault の値が corrupt=<guid>:<field> の形でない: {}", *value));
                    }
                    options.fault_corrupt = std::string(value->substr(CORRUPT_PREFIX.size()));
                }
                else if (argument == "--measure-latency")
                {
                    options.measure_latency_path = std::filesystem::path(*value);
                }
                else if (argument == "--pass-timings")
                {
                    options.pass_timings_path = std::filesystem::path(*value);
                }
                else if (argument == "--draw-mode")
                {
                    if (*value == "shaded")
                    {
                        options.draw_mode = RenderPipeline::DrawMode::Shaded;
                    }
                    else if (*value == "wireframe")
                    {
                        options.draw_mode = RenderPipeline::DrawMode::Wireframe;
                    }
                    else if (*value == "shaded-wireframe")
                    {
                        options.draw_mode = RenderPipeline::DrawMode::ShadedWireframe;
                    }
                    else
                    {
                        return std::unexpected(std::format(
                            "--draw-mode の値が shaded、wireframe、shaded-wireframe のどれでもない: {}", *value));
                    }
                }
                else if (argument == "--debug-view")
                {
                    if (*value == "none")
                    {
                        options.debug_view_mode = RenderPipeline::DebugViewMode::None;
                    }
                    else if (*value == "albedo")
                    {
                        options.debug_view_mode = RenderPipeline::DebugViewMode::Albedo;
                    }
                    else if (*value == "normal")
                    {
                        options.debug_view_mode = RenderPipeline::DebugViewMode::Normal;
                    }
                    else
                    {
                        return std::unexpected(
                            std::format("--debug-view の値が none、albedo、normal のどれでもない: {}", *value));
                    }
                }
                else if (argument == "--resolution")
                {
                    const auto resolution = ParseResolution(*value);
                    if (!resolution)
                    {
                        return std::unexpected(std::format("--resolution の値が <幅>x<高さ> の形でない: {}", *value));
                    }
                    options.resolution = *resolution;
                }
                else if (argument == "--gltf")
                {
                    options.gltf_path = std::filesystem::path(*value);
                }
                else if (argument == "--capture")
                {
                    options.capture_path = std::filesystem::path(*value);
                }
                else if (argument == "--compare")
                {
                    options.compare_path = std::filesystem::path(*value);
                }
                else if (argument == "--emit-protocol")
                {
                    options.emit_protocol_directory = std::string(*value);
                }
                else if (argument == "--session")
                {
                    if (value->empty())
                    {
                        return std::unexpected("--session の値が空");
                    }
                    options.session = std::string(*value);
                }
                else if (argument == "--editor-pid" || argument == "--connect-retry" || argument == "--init-delay-ms")
                {
                    uint32_t number = 0;
                    const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), number);
                    if (error != std::errc() || end != value->data() + value->size())
                    {
                        return std::unexpected(std::format("{} の値が数でない: {}", argument, *value));
                    }
                    if (argument == "--editor-pid")
                    {
                        options.editor_pid = number;
                    }
                    else if (argument == "--connect-retry")
                    {
                        options.connect_retry_seconds = number;
                    }
                    else
                    {
                        options.init_delay_ms = number;
                    }
                }
                else
                {
                    options.editor_endpoint = EditorLink::ParseEndpoint(*value);
                    if (!options.editor_endpoint)
                    {
                        return std::unexpected(std::format("--editor の値が 127.0.0.1:<port> の形でない: {}", *value));
                    }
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
        if ((options.pass_timings_path || options.resolution) && !options.scene)
        {
            return std::unexpected("--pass-timings と --resolution は --scene と一緒に使う");
        }
        if ((options.draw_mode != RenderPipeline::DrawMode::Shaded ||
             options.debug_view_mode != RenderPipeline::DebugViewMode::None) &&
            !options.scene)
        {
            return std::unexpected("--draw-mode と --debug-view は --scene と一緒に使う");
        }
        if (options.scene_file && !options.scene)
        {
            return std::unexpected("--scene-file は --scene と一緒に使う");
        }
        if (options.pix_capture && !(options.pix && options.scene))
        {
            return std::unexpected("--pix-capture は --pix と --scene と一緒に使う");
        }
        if (options.editor_overlay && !options.scene)
        {
            return std::unexpected("--editor-overlay は --scene と一緒に使う");
        }
        if (options.capture_path && options.compare_path)
        {
            return std::unexpected("--capture と --compare は一緒に使えない");
        }
        if (options.null_render && !options.editor_endpoint)
        {
            return std::unexpected("--null-render は --editor と一緒に使う");
        }
        if (options.measure_latency_path && (!options.editor_endpoint || options.null_render || options.scene))
        {
            return std::unexpected("--measure-latency は --editor と一緒に使い、--null-render と --scene とは使えない");
        }
        if (options.gltf_path && options.scene)
        {
            return std::unexpected("--gltf と --scene は一緒に使えない");
        }
        return options;
    }
}

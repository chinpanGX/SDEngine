#include "Runtime/CommandLineArguments.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <regex>

#include "EditorLink/FaultInjector.h"

namespace SDEngine
{
    namespace
    {
        // target は uint32_t か std::optional<uint32_t>。
        Result<void, std::string> StoreNumber(std::string_view argument, std::string_view value, auto& target)
        {
            uint32_t number = 0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (error != std::errc() || end != value.data() + value.size())
            {
                return std::unexpected(std::format("{} の値が数でない: {}", argument, value));
            }
            target = number;
            return {};
        }

        Result<void, std::string> ApplyAssetRoot(ParseState& state, std::string_view value)
        {
            state.options.asset_roots.emplace_back(value);
            return {};
        }

        Result<void, std::string> ApplyFault(ParseState& state, std::string_view value)
        {
            constexpr std::string_view CORRUPT_PREFIX = "corrupt=";
            if (!value.starts_with(CORRUPT_PREFIX) ||
                !EditorLink::FaultInjector::ParseCorrupt(value.substr(CORRUPT_PREFIX.size())))
            {
                return std::unexpected(std::format("--fault の値が corrupt=<guid>:<field> の形でない: {}", value));
            }
            state.options.fault_corrupt = std::string(value.substr(CORRUPT_PREFIX.size()));
            return {};
        }

        Result<void, std::string> ApplyEmitProtocol(ParseState& state, std::string_view value)
        {
            state.options.emit_protocol_directory = std::string(value);
            return {};
        }

        Result<void, std::string> ApplyEditor(ParseState& state, std::string_view value)
        {
            state.options.editor_endpoint = EditorLink::ParseEndpoint(value);
            if (!state.options.editor_endpoint)
            {
                return std::unexpected(std::format("--editor の値が 127.0.0.1:<port> の形でない: {}", value));
            }
            return {};
        }

        Result<void, std::string> ApplySession(ParseState& state, std::string_view value)
        {
            if (value.empty())
            {
                return std::unexpected("--session の値が空");
            }
            state.options.session = std::string(value);
            return {};
        }

        Result<void, std::string> ApplyEditorPid(ParseState& state, std::string_view value)
        {
            return StoreNumber("--editor-pid", value, state.options.editor_pid);
        }

        Result<void, std::string> ApplyConnectRetry(ParseState& state, std::string_view value)
        {
            return StoreNumber("--connect-retry", value, state.options.connect_retry_seconds);
        }

        Result<void, std::string> ApplyInitDelayMs(ParseState& state, std::string_view value)
        {
            return StoreNumber("--init-delay-ms", value, state.options.init_delay_ms);
        }

        Result<void, std::string> ApplyRunTests(ParseState& state, std::string_view value)
        {
            if (value != "edit" && value != "play")
            {
                return std::unexpected(std::format("--run-tests の値は edit か play: {}", value));
            }
            state.options.run_tests = value == "play" ? ScriptTestMode::Play : ScriptTestMode::Edit;
            return {};
        }

        Result<void, std::string> ApplyTestFilter(ParseState& state, std::string_view value)
        {
            // 実行のときに組み立てに失敗すると、引数の誤りだと分かりにくい。ここで確かめる。
            try
            {
                const std::regex filter{std::string(value)};
            }
            catch (const std::regex_error&)
            {
                return std::unexpected(std::format("--test-filter の値が正規表現でない: {}", value));
            }
            state.options.test_filter = std::string(value);
            return {};
        }

        constexpr ValueArgument ARGUMENTS[] = {
            {"--shader-dir", StorePath<&CommandLineOptions::shader_dir>},
            {"--data-dir", StorePath<&CommandLineOptions::data_dir>},
            {"--project-dir", StorePath<&CommandLineOptions::project_dir>},
            {"--asset-root", ApplyAssetRoot},
            {"--gltf", StorePath<&CommandLineOptions::gltf_path>},
            {"--fault", ApplyFault},
            {"--measure-latency", StorePath<&CommandLineOptions::measure_latency_path>},
            {"--emit-protocol", ApplyEmitProtocol},
            {"--emit-script-schema", StorePath<&CommandLineOptions::emit_script_schema_path>},
            {"--dump-debug-overlay", StorePath<&CommandLineOptions::dump_debug_overlay_path>},
            {"--editor", ApplyEditor},
            {"--session", ApplySession},
            {"--editor-pid", ApplyEditorPid},
            {"--connect-retry", ApplyConnectRetry},
            {"--init-delay-ms", ApplyInitDelayMs},
            {"--run-tests", ApplyRunTests},
            {"--test-results", StorePath<&CommandLineOptions::test_results_path>},
            {"--test-filter", ApplyTestFilter},
            {"--persistent-data-dir", StorePath<&CommandLineOptions::persistent_data_dir>},
        };
    }

    const ValueArgument* FindProcessArgument(std::string_view name)
    {
        const auto* const found = std::ranges::find(ARGUMENTS, name, &ValueArgument::name);
        return found == std::end(ARGUMENTS) ? nullptr : found;
    }
}

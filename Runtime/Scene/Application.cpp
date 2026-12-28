#include "pch.h"
#include "Scene/Application.h"

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <system_error>
#include <utility>

#include "Core/ExitedProcessFolders.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"

namespace SDEngine::Scene
{
    namespace
    {
        enum class PathSource : uint8_t
        {
            Temporary,
            Chosen,
            Disabled,
        };

        struct PersistentDataState
        {
            // source が Chosen のときだけ使う。
            std::filesystem::path chosen_path;
            // 決め忘れた起動が本物のセーブに触らないよう、一時のフォルダを既定にする。
            PathSource source = PathSource::Temporary;
            bool is_created = false;
            bool is_error_logged = false;
            // 決めたフォルダに替えたあとも、前に作った一時のフォルダを消せるように、source とは別に持つ。
            bool has_temporary_folder = false;
            bool is_stale_folder_checked = false;
        };

        PersistentDataState& GetState()
        {
            static PersistentDataState state;
            return state;
        }

        std::filesystem::path GetTemporaryRoot()
        {
            std::error_code error;
            return std::filesystem::temp_directory_path(error) / "SDEngine" / "PersistentData";
        }

        std::filesystem::path GetTemporaryPath()
        {
            return GetTemporaryRoot() / std::to_string(GetCurrentProcessId());
        }

        bool RemoveTemporaryFolder()
        {
            const std::filesystem::path path = GetTemporaryPath();
            std::error_code error;
            std::filesystem::remove_all(path, error);
            if (error)
            {
                LogWarning(std::format("一時の保存のフォルダを消せない: {}（{}）", ToUtf8(path.generic_wstring()),
                                       error.message()));
            }
            return !error;
        }

        void PrepareTemporaryFolder(PersistentDataState& state)
        {
            // 強制終了したプロセスは、自分のフォルダを消せない。
            RemoveFoldersOfExitedProcesses(GetTemporaryRoot());
            // プロセス ID は使い回されるので、前のプロセスの残りが同じ名前で残っていることがある。
            // 2 回目からは自分が書いた中身なので、消さない。
            if (!state.is_stale_folder_checked)
            {
                state.is_stale_folder_checked = true;
                static_cast<void>(RemoveTemporaryFolder());
            }
            state.has_temporary_folder = true;
        }

        std::error_code CreateFolder(const std::filesystem::path& path)
        {
            std::error_code error;
            std::filesystem::create_directories(path, error);
            // 同じ名前のファイルがあるとき、create_directories が失敗を返すとは限らない。
            if (!error && !std::filesystem::is_directory(path, error) && !error)
            {
                error = std::make_error_code(std::errc::not_a_directory);
            }
            return error;
        }

        void ResetState(PathSource source, std::filesystem::path chosen_path)
        {
            PersistentDataState& state = GetState();
            state.source = source;
            state.chosen_path = std::move(chosen_path);
            state.is_created = false;
            state.is_error_logged = false;
        }

        // その段を作らない名前。
        bool IsSkippedName(std::string_view name)
        {
            return name.empty() || name == "." || name == "/" || name == " ";
        }

        bool IsReservedName(std::string_view name)
        {
            constexpr std::array<std::string_view, 4> DEVICES = {"CON", "PRN", "AUX", "NUL"};
            std::string upper(name);
            std::ranges::transform(upper, upper.begin(), [](char character) {
                return character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
            });
            if (std::ranges::contains(DEVICES, upper))
            {
                return true;
            }
            return upper.size() == 4 && (upper.starts_with("COM") || upper.starts_with("LPT")) && upper[3] >= '1' &&
                   upper[3] <= '9';
        }

        std::optional<std::string> MakeFolderName(std::string_view name)
        {
            const bool has_control_character =
                std::ranges::any_of(name, [](char character) { return static_cast<uint8_t>(character) < 0x20; });
            if (has_control_character || name.ends_with(' '))
            {
                return std::nullopt;
            }
            std::string folder(name);
            std::ranges::replace_if(
                folder, [](char character) { return std::string_view(R"(.<>:"/\|?*)").contains(character); }, '_');
            if (IsReservedName(folder))
            {
                return std::nullopt;
            }
            return folder;
        }
    }

    std::filesystem::path Application::GetPersistentDataPath()
    {
        PersistentDataState& state = GetState();
        if (state.source == PathSource::Disabled)
        {
            if (!state.is_error_logged)
            {
                state.is_error_logged = true;
                LogError("会社名か製品名がフォルダにできない名前なので、保存のフォルダを使えない");
            }
            return {};
        }

        const bool is_temporary = state.source == PathSource::Temporary;
        std::filesystem::path path = is_temporary ? GetTemporaryPath() : state.chosen_path;
        if (state.is_created)
        {
            return path;
        }
        if (is_temporary)
        {
            PrepareTemporaryFolder(state);
        }
        const std::error_code error = CreateFolder(path);
        state.is_created = !error;
        if (error && !state.is_error_logged)
        {
            state.is_error_logged = true;
            LogError(
                std::format("保存のフォルダを作れない: {}（{}）", ToUtf8(path.generic_wstring()), error.message()));
        }
        return path;
    }

    void SetPersistentDataPath(std::filesystem::path path)
    {
        const PathSource source = path.empty() ? PathSource::Temporary : PathSource::Chosen;
        ResetState(source, std::move(path));
    }

    void DisablePersistentDataPath()
    {
        ResetState(PathSource::Disabled, {});
    }

    std::optional<std::filesystem::path> MakePersistentDataPath(const std::filesystem::path& root,
                                                                std::string_view company_name,
                                                                std::string_view product_name)
    {
        std::filesystem::path path = root;
        for (const std::string_view name : {company_name, product_name})
        {
            if (IsSkippedName(name))
            {
                continue;
            }
            const std::optional<std::string> folder = MakeFolderName(name);
            if (!folder)
            {
                return std::nullopt;
            }
            path /= ToWide(*folder);
        }
        return path;
    }

    void RemoveTemporaryDataPath()
    {
        PersistentDataState& state = GetState();
        if (!state.has_temporary_folder)
        {
            return;
        }
        state.has_temporary_folder = !RemoveTemporaryFolder();
        if (state.source == PathSource::Temporary)
        {
            state.is_created = false;
        }
    }
}

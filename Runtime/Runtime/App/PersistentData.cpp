#include "Runtime/App/PersistentData.h"

#include <cstdint>
#include <format>
#include <utility>

#include <windows.h>
#include <objbase.h>
#include <shlobj_core.h>

#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Scene/Application.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/SaveFile.h"

namespace SDEngine::App
{
    namespace
    {
        void ChoosePath(const std::filesystem::path& path)
        {
            LogInfo(std::format("保存のフォルダ: {}", ToUtf8(path.generic_wstring())));
            Scene::SetPersistentDataPath(path);
        }

        void ChoosePathFromSettings(const std::filesystem::path& root, const Asset::ProjectSettings& settings)
        {
            if (const auto path = Scene::MakePersistentDataPath(root, settings.company_name, settings.product_name))
            {
                ChoosePath(*path);
            }
            else
            {
                Scene::DisablePersistentDataPath();
            }
        }

        bool UsesSettings(const CommandLineOptions& options, const std::optional<std::filesystem::path>& root)
        {
            return ShouldUsePersistentData(options) && !options.persistent_data_dir && root.has_value();
        }
    }

    PersistentDataScope::PersistentDataScope(const CommandLineOptions& options)
    {
        if (options.persistent_data_dir)
        {
            ChoosePath(*options.persistent_data_dir);
        }
    }

    PersistentDataScope::~PersistentDataScope()
    {
        // 一時のフォルダを消す前に書き終える。後で書くと、消したフォルダを作り直す。
        Scene::FlushSaveFiles();
        Scene::ReleasePlayerPrefs();
        Scene::RemoveTemporaryDataPath();
    }

    std::optional<std::filesystem::path> FindPersistentDataRoot()
    {
        PWSTR text = nullptr;
        const HRESULT result = SHGetKnownFolderPath(FOLDERID_LocalAppDataLow, KF_FLAG_DEFAULT, nullptr, &text);
        std::optional<std::filesystem::path> root;
        if (SUCCEEDED(result))
        {
            root = text;
        }
        else
        {
            LogError(std::format("LocalLow のフォルダを得られない（一時のフォルダに保存する）: 0x{:08X}",
                                 static_cast<uint32_t>(result)));
        }
        // 失敗したときも、呼び出し側が解放する決まり。
        CoTaskMemFree(text);
        return root;
    }

    void ApplyPersistentDataPath(const CommandLineOptions& options, const Asset::ProjectSettings& settings,
                                 const std::optional<std::filesystem::path>& root)
    {
        if (UsesSettings(options, root))
        {
            ChoosePathFromSettings(*root, settings);
        }
    }

    void PersistentDataReloader::Update()
    {
        if (const auto changed = this->settings->Update())
        {
            ChoosePathFromSettings(this->root, *changed);
        }
    }

    std::optional<PersistentDataReloader> CreatePersistentDataReloader(const CommandLineOptions& options,
                                                                       const std::filesystem::path& project_directory,
                                                                       const std::optional<std::filesystem::path>& root)
    {
        if (!UsesSettings(options, root))
        {
            return std::nullopt;
        }
        auto settings = Scene::ProjectSettingsReloader::Create(project_directory);
        if (!settings)
        {
            LogWarning(std::format("会社名と製品名の監視を始められない（変更を読み直さない）: 0x{:08X}",
                                   static_cast<uint32_t>(settings.error())));
            return std::nullopt;
        }
        return PersistentDataReloader{.settings = std::move(*settings), .root = *root};
    }
}

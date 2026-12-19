#include "pch.h"
#include "Scene/ScriptTest.h"

#include <fstream>
#include <iterator>

#include <Windows.h>

#include "Scene/SceneLoader.h"

namespace SDEngine::Testing
{
    namespace
    {
        // 登録表と失敗の記録は、エンジンの DLL の中に 1 つだけ持つ。
        // スクリプトの DLL ごとに持つと、実行する側から見えないため。
        std::vector<EditTest>& RegisteredTests()
        {
            static std::vector<EditTest> tests;
            return tests;
        }

        std::vector<PlayTest>& RegisteredPlayTests()
        {
            static std::vector<PlayTest> tests;
            return tests;
        }

        std::vector<TestFailure>& RecordedFailures()
        {
            static std::vector<TestFailure> failures;
            return failures;
        }

        // DLL を読む順に左右されないよう、関数のアドレスからモジュールを引く。
        std::string FindAssemblyName(const void* function)
        {
            HMODULE module = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    static_cast<LPCWSTR>(function), &module))
            {
                return {};
            }
            // MAX_PATH を超えるパスでも切れない長さ。
            std::wstring buffer(32768, L'\0');
            buffer.resize(GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size())));
            return std::filesystem::path(buffer).stem().string();
        }
    }

    EditContext::EditContext(std::filesystem::path project_directory, Asset::PrefabTextSource prefabs,
                             Asset::ScriptTypeSource scripts)
        : project_directory(std::move(project_directory)), prefabs(std::move(prefabs)), scripts(std::move(scripts))
    {
    }

    Scene::Scene& EditContext::CreateScene()
    {
        return *this->scenes.emplace_back(std::make_unique<Scene::Scene>());
    }

    Scene::Scene& EditContext::LoadScene(std::string_view path)
    {
        auto scene = std::make_unique<Scene::Scene>();
        if (auto loaded = LoadSceneFile(*scene, this->project_directory, path, this->prefabs, this->scripts); !loaded)
        {
            RecordTestFailure(path, loaded.error().line, std::move(loaded.error().message));
            throw TestAborted{};
        }
        return *this->scenes.emplace_back(std::move(scene));
    }

    Result<void, Scene::SceneLoadError> LoadSceneFile(Scene::Scene& scene,
                                                      const std::filesystem::path& project_directory,
                                                      std::string_view path, const Asset::PrefabTextSource& prefabs,
                                                      const Asset::ScriptTypeSource& scripts)
    {
        std::ifstream file(project_directory / std::filesystem::path(path), std::ios::binary);
        if (!file)
        {
            return std::unexpected(
                Scene::SceneLoadError{.message = std::format("シーンを読めない: {}: ファイルを開けない", path)});
        }
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        auto loaded = Scene::LoadSceneYaml(scene, text, prefabs, scripts);
        if (!loaded)
        {
            loaded.error().message = std::format("シーンを読めない: {}: {}", path, loaded.error().message);
        }
        return loaded;
    }

    bool RegisterEditTest(std::string_view name, std::string_view file, uint32_t line, EditTestFunction function)
    {
        RegisteredTests().push_back({.assembly = FindAssemblyName(reinterpret_cast<const void*>(function)),
                                     .name = std::string(name),
                                     .file = std::string(file),
                                     .line = line,
                                     .function = function});
        return true;
    }

    bool RegisterPlayTest(std::string_view name, std::string_view file, uint32_t line, std::string_view scene_path,
                          PlayTestFunction function)
    {
        RegisteredPlayTests().push_back({.assembly = FindAssemblyName(reinterpret_cast<const void*>(function)),
                                         .name = std::string(name),
                                         .file = std::string(file),
                                         .line = line,
                                         .scene_path = std::string(scene_path),
                                         .function = function});
        return true;
    }

    std::span<const PlayTest> GetPlayTests()
    {
        return RegisteredPlayTests();
    }

    std::span<const EditTest> GetEditTests()
    {
        return RegisteredTests();
    }

    void RecordTestFailure(std::string_view file, uint32_t line, std::string message)
    {
        RecordedFailures().push_back({.file = std::string(file), .line = line, .message = std::move(message)});
    }

    std::vector<TestFailure> TakeTestFailures()
    {
        return std::exchange(RecordedFailures(), {});
    }
}

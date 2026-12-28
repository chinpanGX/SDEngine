#include "pch.h"
#include "Scene/PlayerPrefs.h"

#include <bit>
#include <cmath>
#include <limits>
#include <system_error>
#include <variant>

#include "Core/AtomicFile.h"
#include "Core/Log.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/StringConversion.h"
#include "Core/StringHash.h"
#include "Scene/Application.h"

namespace SDEngine::Scene
{
    namespace
    {
        using Value = std::variant<int32_t, float, std::string>;

        struct Entry
        {
            // 値が無い行は、消した名前。次に書くまで残し、ファイルを読み直しても消えたままにする。
            std::optional<Value> value;
            bool is_changed = false;
        };

        enum class LoadState : uint8_t
        {
            NotLoaded,
            Loaded,
            NoFolder,
            Unreadable,
        };

        struct Store
        {
            std::unordered_map<std::string, Entry, StringHash, std::equal_to<>> entries;
            // 読んだファイル。途中で保存のフォルダが変わっても、同じファイルに書くために覚える。
            std::filesystem::path path;
            LoadState state = LoadState::NotLoaded;
            // ファイルに残る値を、次に読んだときに使わない。
            bool is_all_deleted = false;
        };

        // スクリプトの DLL と同じ値を見るため、表はヘッダに置かない。
        Store& GetStore()
        {
            static Store store;
            return store;
        }

        std::string_view UntilNull(std::string_view text)
        {
            return text.substr(0, text.find('\0'));
        }

        // 無いファイルは、空の optional を返す。
        Result<std::optional<std::string>> ReadWholeFile(const std::filesystem::path& path)
        {
            const HANDLE file =
                CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                const DWORD error = GetLastError();
                if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
                {
                    return std::nullopt;
                }
                return std::unexpected(HRESULT_FROM_WIN32(error));
            }
            std::string text;
            std::array<char, 4096> buffer;
            DWORD size = 0;
            HRESULT result = S_OK;
            do
            {
                if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &size, nullptr))
                {
                    result = HRESULT_FROM_WIN32(GetLastError());
                    break;
                }
                text.append(buffer.data(), size);
            } while (size > 0);
            CloseHandle(file);
            if (FAILED(result))
            {
                return std::unexpected(result);
            }
            return text;
        }

        nlohmann::json ToJson(int32_t value)
        {
            return {{"int", value}};
        }

        // JSON の数に書けない値は、文字列で書く。
        nlohmann::json ToJson(float value)
        {
            if (std::isnan(value))
            {
                return {{"float", "NaN"}};
            }
            if (std::isinf(value))
            {
                return {{"float", value > 0.0f ? "Infinity" : "-Infinity"}};
            }
            return {{"float", FieldToJson(value)}};
        }

        nlohmann::json ToJson(const std::string& value)
        {
            return {{"string", value}};
        }

        std::optional<Value> ReadFloat(const nlohmann::json& json)
        {
            using Limits = std::numeric_limits<float>;
            if (json == "NaN")
            {
                return Limits::quiet_NaN();
            }
            if (json == "Infinity")
            {
                return Limits::infinity();
            }
            if (json == "-Infinity")
            {
                return -Limits::infinity();
            }
            float value = 0.0f;
            return FieldFromJson(json, value) ? std::optional<Value>(value) : std::nullopt;
        }

        std::optional<Value> ReadValue(const nlohmann::json& json)
        {
            if (!json.is_object() || json.size() != 1)
            {
                return std::nullopt;
            }
            const auto item = json.begin();
            if (item.key() == "int")
            {
                int32_t value = 0;
                return FieldFromJson(item.value(), value) ? std::optional<Value>(value) : std::nullopt;
            }
            if (item.key() == "float")
            {
                return ReadFloat(item.value());
            }
            if (item.key() == "string" && item.value().is_string())
            {
                return item.value().get<std::string>();
            }
            return std::nullopt;
        }

        void ReadEntries(Store& store, std::string_view text)
        {
            const nlohmann::json root = nlohmann::json::parse(text, nullptr, false);
            if (!root.is_object())
            {
                LogWarning(std::format("PlayerPrefs のファイルが壊れているので、空で始める: {}",
                                       ToUtf8(store.path.generic_wstring())));
                return;
            }
            for (const auto& [name, json] : root.items())
            {
                if (auto value = ReadValue(json))
                {
                    // まだ書いていない変更の行があれば、そちらを残す。
                    store.entries.try_emplace(name, Entry{.value = std::move(value)});
                }
                else
                {
                    LogWarning(std::format("PlayerPrefs の値を読めないので捨てた: {}", name));
                }
            }
        }

        // 空のパスと無いファイルは、何もしない。
        void RemoveFile(const std::filesystem::path& path)
        {
            if (path.empty())
            {
                return;
            }
            std::error_code error;
            std::filesystem::remove(path, error);
            if (error)
            {
                LogError(std::format("PlayerPrefs のファイルを消せない: {}: {}", ToUtf8(path.generic_wstring()),
                                     error.message()));
            }
        }

        Store& GetLoadedStore()
        {
            Store& store = GetStore();
            if (store.state != LoadState::NotLoaded)
            {
                return store;
            }
            const std::filesystem::path folder = Application::GetPersistentDataPath();
            if (folder.empty())
            {
                // 空のパスに名前をつなぐと、作業フォルダのファイルを読み書きする。
                store.state = LoadState::NoFolder;
                return store;
            }
            store.path = folder / "PlayerPrefs.json";
            const auto text = ReadWholeFile(store.path);
            if (!text)
            {
                LogError(std::format("PlayerPrefs のファイルを開けないので、空で始める: {}: 0x{:08X}",
                                     ToUtf8(store.path.generic_wstring()), static_cast<uint32_t>(text.error())));
                store.state = LoadState::Unreadable;
                return store;
            }
            store.state = LoadState::Loaded;
            if (text->has_value() && !store.is_all_deleted)
            {
                ReadEntries(store, **text);
            }
            return store;
        }

        template <typename T> const T* FindValue(const Store& store, std::string_view name)
        {
            const auto found = store.entries.find(name);
            return found != store.entries.end() && found->second.value ? std::get_if<T>(&*found->second.value)
                                                                       : nullptr;
        }

        template <typename T> const T* FindLoadedValue(std::string_view name)
        {
            return FindValue<T>(GetLoadedStore(), UntilNull(name));
        }

        bool IsSame(int32_t left, int32_t right)
        {
            return left == right;
        }

        // == では、NaN が毎回変わったことになり、-0 への変更を見落とす。
        bool IsSame(float left, float right)
        {
            return std::bit_cast<uint32_t>(left) == std::bit_cast<uint32_t>(right);
        }

        bool IsSame(std::string_view left, std::string_view right)
        {
            return left == right;
        }

        // 毎フレーム同じ値を入れても、確保と書き込みを増やさない。
        template <typename T, typename Input> void SetValue(std::string_view full_name, Input value)
        {
            const std::string_view name = UntilNull(full_name);
            Store& store = GetLoadedStore();
            if (const T* current = FindValue<T>(store, name); current != nullptr && IsSame(*current, value))
            {
                return;
            }
            auto found = store.entries.find(name);
            if (found == store.entries.end())
            {
                found = store.entries.try_emplace(std::string(name)).first;
            }
            found->second = Entry{.value = Value(T(value)), .is_changed = true};
        }

        bool HasChanges(const Store& store)
        {
            return store.is_all_deleted ||
                   std::ranges::any_of(store.entries, [](const auto& item) { return item.second.is_changed; });
        }

        std::string MakeFileText(const Store& store)
        {
            nlohmann::json root = nlohmann::json::object();
            for (const auto& [name, entry] : store.entries)
            {
                if (entry.value)
                {
                    root[name] = std::visit([](const auto& value) { return ToJson(value); }, *entry.value);
                }
            }
            // 不正な UTF-8 で例外を投げないよう、置き換えて書く。
            return root.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
        }

        Result<void, std::string> WriteStore(Store& store)
        {
            if (store.state == LoadState::NoFolder)
            {
                return std::unexpected("保存のフォルダが無い");
            }
            const std::string path = ToUtf8(store.path.generic_wstring());
            if (store.state == LoadState::Unreadable)
            {
                return std::unexpected(std::format("前の値を読めなかったので、上書きしない: {}", path));
            }
            if (!HasChanges(store))
            {
                return {};
            }
            std::error_code error;
            std::filesystem::create_directories(store.path.parent_path(), error);
            if (error)
            {
                return std::unexpected(std::format("フォルダを作れない: {}: {}", path, error.value()));
            }
            if (const auto written = WriteFileAtomically(store.path, MakeFileText(store)); !written)
            {
                return std::unexpected(
                    std::format("ファイルに書けない: {}: 0x{:08X}", path, static_cast<uint32_t>(written.error())));
            }
            store.is_all_deleted = false;
            std::erase_if(store.entries, [](const auto& item) { return !item.second.value; });
            for (auto& [name, entry] : store.entries)
            {
                entry.is_changed = false;
            }
            return {};
        }
    }

    void PlayerPrefs::SetInt(std::string_view name, int32_t value)
    {
        SetValue<int32_t>(name, value);
    }

    void PlayerPrefs::SetFloat(std::string_view name, float value)
    {
        SetValue<float>(name, value);
    }

    void PlayerPrefs::SetString(std::string_view name, std::string_view value)
    {
        SetValue<std::string>(name, UntilNull(value));
    }

    int32_t PlayerPrefs::GetInt(std::string_view name, int32_t default_value)
    {
        const int32_t* value = FindLoadedValue<int32_t>(name);
        return value != nullptr ? *value : default_value;
    }

    float PlayerPrefs::GetFloat(std::string_view name, float default_value)
    {
        const float* value = FindLoadedValue<float>(name);
        return value != nullptr ? *value : default_value;
    }

    std::string PlayerPrefs::GetString(std::string_view name, std::string_view default_value)
    {
        const std::string* value = FindLoadedValue<std::string>(name);
        return value != nullptr ? *value : std::string(default_value);
    }

    bool PlayerPrefs::HasKey(std::string_view name)
    {
        const Store& store = GetLoadedStore();
        const auto found = store.entries.find(UntilNull(name));
        return found != store.entries.end() && found->second.value.has_value();
    }

    void PlayerPrefs::DeleteKey(std::string_view name)
    {
        // 読めていないあいだは、ファイルにその名前があるかもしれないので、無い名前でも覚える。
        if (HasKey(name) || GetLoadedStore().state != LoadState::Loaded)
        {
            GetLoadedStore().entries.insert_or_assign(std::string(UntilNull(name)), Entry{.is_changed = true});
        }
    }

    void PlayerPrefs::DeleteAll()
    {
        Store& store = GetLoadedStore();
        if (store.state != LoadState::Loaded ||
            std::ranges::any_of(store.entries, [](const auto& item) { return item.second.value.has_value(); }))
        {
            store.entries.clear();
            store.is_all_deleted = true;
        }
    }

    Result<void, std::string> PlayerPrefs::Save()
    {
        auto written = WriteStore(GetLoadedStore());
        if (!written)
        {
            LogError(std::format("PlayerPrefs を保存できない: {}", written.error()));
        }
        return written;
    }

    void ReleasePlayerPrefs()
    {
        Store& store = GetStore();
        // 使っていなければ、フォルダもログも作らない。
        if (!HasChanges(store))
        {
            store = {};
            return;
        }
        if (store.state != LoadState::Loaded)
        {
            store.state = LoadState::NotLoaded;
        }
        if (PlayerPrefs::Save())
        {
            store = {};
            return;
        }
        std::erase_if(store.entries, [](const auto& item) { return !item.second.is_changed; });
        store.path.clear();
        store.state = LoadState::NotLoaded;
    }

    void ClearAllPlayerPrefs()
    {
        Store& store = GetStore();
        const std::filesystem::path read_path = std::move(store.path);
        // 読み込みを通さない。壊れたファイルの警告を出さず、開けない状態も引き継がないため。
        store = {};
        std::filesystem::path current_path;
        if (const std::filesystem::path folder = Application::GetPersistentDataPath(); !folder.empty())
        {
            current_path = folder / "PlayerPrefs.json";
        }
        // 会社名か製品名を変えたあとは、読んだファイルと今のファイルが違う。片方だけでは値が残る。
        RemoveFile(read_path);
        if (current_path != read_path)
        {
            RemoveFile(current_path);
        }
    }
}

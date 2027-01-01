#include "pch.h"
#include "Scene/SaveFile.h"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <exception>
#include <filesystem>
#include <format>
#include <iterator>
#include <mutex>
#include <new>
#include <optional>
#include <system_error>

#include "Core/Async.h"
#include "Core/AtomicFile.h"
#include "Core/FrameTiming.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Core/TaskCompletionSource.h"
#include "Core/TaskVoid.h"
#include "Core/TerminateHandler.h"
#include "Scene/Application.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 壊れたファイルや、ほかの大きなファイルを、全部メモリーに読まないための上限。
        constexpr uint64_t MAX_FILE_SIZE = 64ull * 1024 * 1024;
        constexpr std::wstring_view EXTENSION = L".json";
        constexpr std::wstring_view BACKUP_EXTENSION = L".json.bak";

        struct SavePaths
        {
            std::filesystem::path current;
            std::filesystem::path backup;
        };

        struct Envelope
        {
            Detail::SaveHeader header;
            nlohmann::json data;
        };

        // is_found が真で envelope が空なら、壊れたファイル。
        struct LoadedFile
        {
            bool is_found = false;
            std::optional<Envelope> envelope;
        };

        struct ListedFile
        {
            std::wstring name;
            bool is_backup = false;
        };

        std::unexpected<SaveError> Fail(SaveErrorCode code, std::string message)
        {
            LogError(message);
            return std::unexpected(SaveError{code, std::move(message)});
        }

        std::unexpected<SaveError> FailIo(std::string_view name, std::string_view action, HRESULT error)
        {
            return Fail(SaveErrorCode::Io,
                        std::format("セーブ「{}」{}: 0x{:08X}", name, action, static_cast<uint32_t>(error)));
        }

        bool IsUsableCharacter(wchar_t character)
        {
            if (character == L'-' || character == L'_' || character == L' ')
            {
                return true;
            }
            WORD type = 0;
            return GetStringTypeW(CT_CTYPE1, &character, 1, &type) && (type & (C1_ALPHA | C1_DIGIT)) != 0;
        }

        bool IsUsableName(std::wstring_view name)
        {
            if (name.empty() || !std::ranges::all_of(name, IsUsableCharacter))
            {
                return false;
            }
            // Windows は、予約名の後ろの空白を無視する。
            return !IsReservedName(ToUtf8(name.substr(0, name.find_last_not_of(L' ') + 1)));
        }

        // 不正な UTF-8 なら nullopt。ToWide は U+FFFD に置き換えるので、不正な名前を見分けられない。
        std::optional<std::wstring> ToWideStrict(std::string_view text)
        {
            if (text.empty())
            {
                return std::wstring();
            }
            const int32_t source_size = static_cast<int32_t>(text.size());
            const int32_t size =
                MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), source_size, nullptr, 0);
            if (size <= 0)
            {
                return std::nullopt;
            }
            std::wstring wide(static_cast<size_t>(size), L'\0');
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), source_size, wide.data(), size);
            return wide;
        }

        Result<std::wstring, SaveError> CheckName(std::string_view name)
        {
            std::optional<std::wstring> wide = ToWideStrict(name);
            if (!wide)
            {
                return Fail(SaveErrorCode::InvalidName, "セーブの名前が正しい UTF-8 でない");
            }
            if (!IsUsableName(*wide))
            {
                return Fail(SaveErrorCode::InvalidName,
                            std::format("セーブの名前「{}」は使えない。文字、数字、-、_、空白だけを使う", name));
            }
            return std::move(*wide);
        }

        // 保存のフォルダが無ければ空。空のパスに名前をつなぐと、作業フォルダのファイルを読み書きする。
        std::filesystem::path GetSaveFolder()
        {
            const std::filesystem::path folder = Application::GetPersistentDataPath();
            return folder.empty() ? folder : folder / "Saves";
        }

        SavePaths MakePaths(const std::filesystem::path& folder, const std::wstring& name)
        {
            return {folder / (name + std::wstring(EXTENSION)), folder / (name + std::wstring(BACKUP_EXTENSION))};
        }

        Result<SavePaths, SaveError> FindPaths(std::string_view name, const std::wstring& wide_name)
        {
            const std::filesystem::path folder = GetSaveFolder();
            if (folder.empty())
            {
                return Fail(SaveErrorCode::Io, std::format("保存のフォルダが無いので、セーブ「{}」を使えない", name));
            }
            return MakePaths(folder, wide_name);
        }

        template <typename T> std::optional<T> ReadInteger(const nlohmann::json& json, const char* key)
        {
            const auto found = json.find(key);
            if (found == json.end() || !found->is_number_integer())
            {
                return std::nullopt;
            }
            if (found->is_number_unsigned())
            {
                const uint64_t value = found->get<uint64_t>();
                return std::in_range<T>(value) ? std::optional(static_cast<T>(value)) : std::nullopt;
            }
            const int64_t value = found->get<int64_t>();
            return std::in_range<T>(value) ? std::optional(static_cast<T>(value)) : std::nullopt;
        }

        std::optional<Envelope> ParseEnvelope(std::string_view text)
        {
            auto json = Detail::ParseJsonObject(text);
            if (!json)
            {
                return std::nullopt;
            }
            const auto version = ReadInteger<int32_t>(*json, "version");
            const auto saved_at = ReadInteger<int64_t>(*json, "savedAt");
            const auto data = json->find("data");
            if (!version || !saved_at || data == json->end() || !data->is_object())
            {
                return std::nullopt;
            }
            return Envelope{{*version, std::chrono::sys_seconds(std::chrono::seconds(*saved_at))}, std::move(*data)};
        }

        // 失敗は、あるのに開けないとき。壊れたとは分からないので、呼ぶ側は .bak で代えず、上書きもしない。
        Result<LoadedFile> LoadFile(const std::filesystem::path& path)
        {
            const auto text = ReadWholeFile(path, MAX_FILE_SIZE);
            if (!text)
            {
                if (text.error() == HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE))
                {
                    return LoadedFile{.is_found = true};
                }
                return std::unexpected(text.error());
            }
            if (!text->has_value())
            {
                return LoadedFile{};
            }
            return LoadedFile{.is_found = true, .envelope = ParseEnvelope(**text)};
        }

        // 消したら真、無ければ偽。
        Result<bool> DeleteIfExists(const std::filesystem::path& path)
        {
            if (DeleteFileW(path.c_str()))
            {
                return true;
            }
            const DWORD error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            {
                return false;
            }
            return std::unexpected(HRESULT_FROM_WIN32(error));
        }

        // Windows のファイルの名前と同じ比べ方。
        int32_t CompareNames(std::wstring_view left, std::wstring_view right)
        {
            return CompareStringOrdinal(left.data(), static_cast<int32_t>(left.size()), right.data(),
                                        static_cast<int32_t>(right.size()), TRUE);
        }

        std::optional<std::wstring> RemoveExtension(std::wstring_view file_name, std::wstring_view extension)
        {
            if (file_name.size() <= extension.size())
            {
                return std::nullopt;
            }
            const size_t size = file_name.size() - extension.size();
            if (CompareNames(file_name.substr(size), extension) != CSTR_EQUAL ||
                !IsUsableName(file_name.substr(0, size)))
            {
                return std::nullopt;
            }
            return std::wstring(file_name.substr(0, size));
        }

        std::optional<ListedFile> ToListedFile(std::wstring_view file_name)
        {
            if (auto name = RemoveExtension(file_name, EXTENSION))
            {
                return ListedFile{std::move(*name), false};
            }
            if (auto name = RemoveExtension(file_name, BACKUP_EXTENSION))
            {
                return ListedFile{std::move(*name), true};
            }
            return std::nullopt;
        }

        Result<std::string, SaveError> MakeSaveBytes(std::string_view name, const StructInfo& info, const void* value,
                                                     int32_t version, std::chrono::sys_seconds saved_at)
        {
            auto data = Detail::StructToJson(info, value);
            if (!data)
            {
                return Fail(SaveErrorCode::BadValue,
                            std::format("セーブ「{}」に書けない値がある: {}", name, data.error()));
            }
            nlohmann::ordered_json json;
            json["version"] = version;
            json["savedAt"] = static_cast<int64_t>(saved_at.time_since_epoch().count());
            json["data"] = std::move(*data);
            std::string bytes = json.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
            if (bytes.size() > MAX_FILE_SIZE)
            {
                return Fail(SaveErrorCode::BadValue, std::format("セーブ「{}」が 64 MB を超えるので、書かない", name));
            }
            return bytes;
        }

        // 保存のフォルダを自分で調べない。ワーカーからも呼ぶので、パスは呼ぶ側がメインスレッドで決める。
        Result<void, SaveError> WriteSaveBytes(std::string_view name, const SavePaths& paths, std::string_view bytes,
                                               int32_t version, const Detail::ReadSaveValue& read_value)
        {
            std::error_code error;
            std::filesystem::create_directories(paths.current.parent_path(), error);
            if (error)
            {
                return Fail(SaveErrorCode::Io,
                            std::format("セーブ「{}」のフォルダを作れない: {}", name, error.message()));
            }
            const auto current = LoadFile(paths.current);
            if (!current)
            {
                return FailIo(name, "の前のファイルを開けないので、上書きしない", current.error());
            }
            // 壊れたファイルを .bak に移すと、読める最後のセーブを失う。
            // 版が違えば、種類が合わなくても壊れていない。前の構造体で読める。
            const std::optional<Envelope>& envelope = current->envelope;
            const bool is_good = envelope && (envelope->header.version != version || read_value(envelope->data));
            const auto written = is_good ? WriteFileAtomically(paths.current, bytes, paths.backup)
                                         : WriteFileAtomically(paths.current, bytes);
            if (!written)
            {
                return FailIo(name, "を書けない", written.error());
            }
            return {};
        }

        std::chrono::sys_seconds GetNow()
        {
            return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        }

        struct SaveJob
        {
            std::string name;
            SavePaths paths;
            const StructInfo* info = nullptr;
            std::shared_ptr<const void> value;
            int32_t version = 1;
            Detail::ReadSaveValue read_value;
            std::chrono::sys_seconds saved_at;
            TaskCompletionSource<Result<void, SaveError>> completion;
        };

        // 名前が違っても 1 つの列で順に書く。大文字と小文字だけが違う名前も、頼んだ順になる。
        struct SaveQueue
        {
            std::mutex mutex;
            std::deque<SaveJob> jobs;
            bool is_writing = false;
            std::condition_variable written;
        };

        SaveQueue save_queue;

        void FinishWriting()
        {
            {
                const std::scoped_lock lock(save_queue.mutex);
                save_queue.is_writing = false;
            }
            save_queue.written.notify_all();
        }

        Result<void, SaveError> WriteJob(const SaveJob& job)
        {
            const auto bytes = MakeSaveBytes(job.name, *job.info, job.value.get(), job.version, job.saved_at);
            if (!bytes)
            {
                return std::unexpected(bytes.error());
            }
            return WriteSaveBytes(job.name, job.paths, *bytes, job.version, job.read_value);
        }

        // 列が空になるまで書く。waits が偽なら、ほかのスレッドが書いているときは、そのスレッドに任せて戻る。
        // 真なら、自分でも書く。ワーカーが全部ふさがっていても、待つ側が固まらないようにするため。
        void RunSaveJobs(bool waits)
        {
            while (true)
            {
                std::optional<SaveJob> job;
                {
                    std::unique_lock lock(save_queue.mutex);
                    if (save_queue.is_writing && !waits)
                    {
                        return;
                    }
                    save_queue.written.wait(lock, [] { return !save_queue.is_writing; });
                    if (save_queue.jobs.empty())
                    {
                        return;
                    }
                    job.emplace(std::move(save_queue.jobs.front()));
                    save_queue.jobs.pop_front();
                    save_queue.is_writing = true;
                }

                Result<void, SaveError> result;
                try
                {
                    result = WriteJob(*job);
                }
                catch (const std::bad_alloc&)
                {
                    FinishWriting();
                    throw;
                }
                catch (...)
                {
                    // スクリプトの型のコンストラクタは、std::exception を継がない例外も投げる。
                    // 受けずに抜けると is_writing が真のまま残り、次の書き込みと読み出しが永久に待つ。
                    result = Fail(SaveErrorCode::Io, std::format("セーブ「{}」を書く途中で例外が出た: {}", job->name,
                                                                 DescribeException(std::current_exception())));
                }
                FinishWriting();
                // ロックの外で渡す。再開した続きが、また WriteAsync を呼べるようにするため。
                job->completion.TrySetResult(std::move(result));
            }
        }

        TaskVoid RunSaveJobsOnWorker()
        {
            co_await Async::SwitchToThreadPool();
            RunSaveJobs(false);
        }
    }

    Result<void, SaveError> Detail::WriteSave(std::string_view name, const StructInfo& info, const void* value,
                                              int32_t version, const ReadSaveValue& read_value)
    {
        FlushSaveFiles();
        const auto wide_name = CheckName(name);
        if (!wide_name)
        {
            return std::unexpected(wide_name.error());
        }
        const auto bytes = MakeSaveBytes(name, info, value, version, GetNow());
        if (!bytes)
        {
            return std::unexpected(bytes.error());
        }
        const auto paths = FindPaths(name, *wide_name);
        if (!paths)
        {
            return std::unexpected(paths.error());
        }
        return WriteSaveBytes(name, *paths, *bytes, version, read_value);
    }

    Task<Result<void, SaveError>> Detail::WriteSaveAsync(std::string name, const StructInfo& info,
                                                         std::shared_ptr<const void> value, int32_t version,
                                                         ReadSaveValue read_value)
    {
        const auto wide_name = CheckName(name);
        if (!wide_name)
        {
            co_return std::unexpected(wide_name.error());
        }
        auto paths = FindPaths(name, *wide_name);
        if (!paths)
        {
            co_return std::unexpected(paths.error());
        }
        TaskCompletionSource<Result<void, SaveError>> completion;
        Task<Result<void, SaveError>> written = completion.GetTask();
        {
            const std::scoped_lock lock(save_queue.mutex);
            save_queue.jobs.push_back(SaveJob{.name = std::move(name),
                                              .paths = std::move(*paths),
                                              .info = &info,
                                              .value = std::move(value),
                                              .version = version,
                                              .read_value = std::move(read_value),
                                              .saved_at = GetNow(),
                                              .completion = std::move(completion)});
        }
        RunSaveJobsOnWorker().Forget();
        Result<void, SaveError> result = co_await written;
        // 書き終わりは、ワーカーか FlushSaveFiles の中で届く。SwitchToMainThread は、メインスレッドでは止まらず、
        // FlushSaveFiles の中で続きが動くので使わない。
        co_await Async::WaitForTiming(FrameTiming::Simulation);
        co_return result;
    }

    void FlushSaveFiles()
    {
        RunSaveJobs(true);
    }

    Result<Detail::SaveHeader, SaveError> Detail::ReadSave(std::string_view name, const ReadSaveValue& read_value)
    {
        FlushSaveFiles();
        const auto wide_name = CheckName(name);
        if (!wide_name)
        {
            return std::unexpected(wide_name.error());
        }
        const auto paths = FindPaths(name, *wide_name);
        if (!paths)
        {
            return std::unexpected(paths.error());
        }
        const auto current = LoadFile(paths->current);
        if (!current)
        {
            return FailIo(name, "を開けない", current.error());
        }
        if (current->envelope && read_value(current->envelope->data))
        {
            return current->envelope->header;
        }
        const auto backup = LoadFile(paths->backup);
        if (!backup)
        {
            return FailIo(name, "の 1 つ前のファイルを開けない", backup.error());
        }
        if (!current->is_found && !backup->is_found)
        {
            // 初めて遊ぶときの正しい形なので、ログは出さない。
            return std::unexpected(SaveError{SaveErrorCode::NotFound, std::format("セーブ「{}」が無い", name)});
        }
        const std::string_view state = current->is_found ? "が壊れている" : "のファイルが無い";
        if (backup->envelope && read_value(backup->envelope->data))
        {
            LogWarning(std::format("セーブ「{}」{}ので、1 つ前のセーブを読んだ", name, state));
            return backup->envelope->header;
        }
        std::string message = std::format("セーブ「{}」{}。1 つ前のセーブも読めない", name, state);
        LogWarning(message);
        return std::unexpected(SaveError{SaveErrorCode::Broken, std::move(message)});
    }

    bool SaveFile::Exists(std::string_view name)
    {
        FlushSaveFiles();
        const std::optional<std::wstring> wide_name = ToWideStrict(name);
        if (!wide_name || !IsUsableName(*wide_name))
        {
            return false;
        }
        const std::filesystem::path folder = GetSaveFolder();
        if (folder.empty())
        {
            return false;
        }
        const SavePaths paths = MakePaths(folder, *wide_name);
        std::error_code error;
        return std::filesystem::is_regular_file(paths.current, error) ||
               std::filesystem::is_regular_file(paths.backup, error);
    }

    Result<void, SaveError> SaveFile::Delete(std::string_view name)
    {
        FlushSaveFiles();
        const auto wide_name = CheckName(name);
        if (!wide_name)
        {
            return std::unexpected(wide_name.error());
        }
        const auto paths = FindPaths(name, *wide_name);
        if (!paths)
        {
            return std::unexpected(paths.error());
        }
        // .json を先に消すと、途中で止まったときに、.bak の古いセーブが戻る。
        const auto backup = DeleteIfExists(paths->backup);
        if (!backup)
        {
            return FailIo(name, "の 1 つ前のファイルを消せない", backup.error());
        }
        const auto current = DeleteIfExists(paths->current);
        if (!current)
        {
            return FailIo(name, "を消せない", current.error());
        }
        if (!*backup && !*current)
        {
            return std::unexpected(SaveError{SaveErrorCode::NotFound, std::format("セーブ「{}」が無い", name)});
        }
        return {};
    }

    std::vector<std::string> SaveFile::List()
    {
        FlushSaveFiles();
        const std::filesystem::path folder = GetSaveFolder();
        if (folder.empty())
        {
            return {};
        }
        std::vector<ListedFile> files;
        std::error_code error;
        for (std::filesystem::directory_iterator entry(folder, error);
             !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
        {
            std::error_code type_error;
            if (!entry->is_regular_file(type_error))
            {
                continue;
            }
            if (auto file = ToListedFile(entry->path().filename().native()))
            {
                files.push_back(std::move(*file));
            }
        }
        if (error)
        {
            if (error != std::errc::no_such_file_or_directory)
            {
                LogError(std::format("セーブのフォルダを読めない: {}: {}", ToUtf8(folder.generic_wstring()),
                                     error.message()));
            }
            return {};
        }

        // 同じ名前では .json を先に並べ、その綴りを残す。
        std::ranges::sort(files, [](const ListedFile& left, const ListedFile& right) {
            const int32_t order = CompareNames(left.name, right.name);
            return order == CSTR_EQUAL ? !left.is_backup && right.is_backup : order == CSTR_LESS_THAN;
        });
        const auto repeated = std::ranges::unique(files, [](const ListedFile& left, const ListedFile& right) {
            return CompareNames(left.name, right.name) == CSTR_EQUAL;
        });
        files.erase(repeated.begin(), repeated.end());

        std::vector<std::string> names;
        names.reserve(files.size());
        for (const ListedFile& file : files)
        {
            names.push_back(ToUtf8(file.name));
        }
        return names;
    }
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <windows.h>

#include "Common/HeldFile.h"
#include "Common/PlayerPrefsGuard.h"
#include "Common/SaveFileGuard.h"
#include "Common/TaskTestHelpers.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Core/Async.h"
#include "Core/FrameTiming.h"
#include "Core/Log.h"
#include "Core/Reflection/Reflect.h"
#include "Core/Task.h"
#include "Core/TaskScheduler.h"
#include "Core/TaskVoid.h"
#include "Runtime/App/PersistentData.h"
#include "Runtime/CommandLine.h"
#include "Scene/Application.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/SaveFile.h"
#include "Scene/SceneManagerTestScene.h"

namespace
{
    using SDEngine::CommandLineOptions;
    using SDEngine::FrameTiming;
    using SDEngine::TaskScheduler;
    using SDEngine::TaskVoid;
    using SDEngine::App::PersistentDataScope;
    using SDEngine::Scene::Application;
    using SDEngine::Scene::FlushSaveFiles;
    using SDEngine::Scene::PlayerPrefs;
    using SDEngine::Scene::SaveError;
    using SDEngine::Scene::SaveErrorCode;
    using SDEngine::Scene::SaveFile;
    using SDEngine::Tests::HeldFile;
    using SDEngine::Tests::PlayerPrefsGuard;
    using SDEngine::Tests::PumpMainThreadUntil;
    using SDEngine::Tests::ReadAllBytes;
    using SDEngine::Tests::RunFrame;
    using SDEngine::Tests::SaveFileGuard;
    using SDEngine::Tests::SceneSwitchFixture;
    using SDEngine::Tests::TemporaryDirectory;
    using SDEngine::Tests::WriteTextFile;

    using SaveResult = SDEngine::Result<void, SaveError>;
    // WriteAsync の結果の置き場。続きが動くまで空。
    using Slot = std::shared_ptr<std::optional<SaveResult>>;

    struct SaCount
    {
        int32_t count = 10;
    };
    SDENGINE_STRUCT(SaCount, SDENGINE_FIELD(count))

    struct SaAll
    {
        int32_t count = 10;
        std::string name = "n";
        std::vector<int32_t> numbers{1, 2};
        [[nodiscard]] bool operator==(const SaAll&) const = default;
    };
    SDENGINE_STRUCT(SaAll, SDENGINE_FIELD(count), SDENGINE_FIELD(name), SDENGINE_FIELD(numbers))

    struct SaReal
    {
        float value = 1.0f;
    };
    SDENGINE_STRUCT(SaReal, SDENGINE_FIELD(value))

    struct SaText
    {
        std::string text;
    };
    SDENGINE_STRUCT(SaText, SDENGINE_FIELD(text))

    // 真のあいだ、SaThrowing の既定のコンストラクタが int を投げる。ワーカーからも読む。
    std::atomic<bool> throws_on_construction = false;

    // スクリプトの型が、std::exception を継がない例外を投げる場合の代わり。
    struct SaThrowing
    {
        int32_t count = 0;

        SaThrowing()
        {
            if (throws_on_construction.load())
            {
                throw 7;
            }
        }
    };
    SDENGINE_STRUCT(SaThrowing, SDENGINE_FIELD(count))

    // ワーカーからも出るので、ロックして足す。
    struct LogCapture
    {
        std::mutex mutex;
        std::vector<std::string> warnings;
        std::vector<std::string> errors;
        SDEngine::LogSinkHandle handle;

        LogCapture()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  const std::scoped_lock lock(this->mutex);
                  if (entry.level == SDEngine::LogLevel::Warning)
                  {
                      this->warnings.push_back(entry.message);
                  }
                  if (entry.level == SDEngine::LogLevel::Error)
                  {
                      this->errors.push_back(entry.message);
                  }
              }))
        {
        }

        ~LogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        LogCapture(const LogCapture&) = delete;
        LogCapture& operator=(const LogCapture&) = delete;

        // 前に調べたあとに出た分だけを見る。
        void CheckCounts(uint64_t warning_count, uint64_t error_count)
        {
            const std::scoped_lock lock(this->mutex);
            CHECK(this->warnings.size() == warning_count);
            CHECK(this->errors.size() == error_count);
            this->warnings.clear();
            this->errors.clear();
        }
    };

    TaskVoid HoldWorker(std::shared_future<void> signal, std::shared_ptr<std::atomic<uint32_t>> held_count)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        held_count->fetch_add(1);
        signal.wait();
    }

    // ワーカーを全部、合図まで待たせる。書き込みが始まる前の形を、いつも同じに作るため。
    // TaskScheduler より後に作る。先に作ると、スケジューラの破棄が、合図の来ないワーカーを待って固まる。
    class WorkerBlock
    {
      public:
        explicit WorkerBlock(TaskScheduler& scheduler)
        {
            const std::shared_future<void> signal = this->release.get_future().share();
            const auto held_count = std::make_shared<std::atomic<uint32_t>>(0);
            const uint32_t worker_count = scheduler.GetWorkerCount();
            for (uint32_t index = 0; index < worker_count; ++index)
            {
                HoldWorker(signal, held_count).Forget();
            }
            // 全部が止まる前に書き込みを頼むと、空いたワーカーが先に書く。
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (held_count->load() < worker_count && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::yield();
            }
            CHECK(held_count->load() == worker_count);
        }

        ~WorkerBlock()
        {
            this->Release();
        }

        WorkerBlock(const WorkerBlock&) = delete;
        WorkerBlock& operator=(const WorkerBlock&) = delete;

        void Release()
        {
            if (!this->is_released)
            {
                this->is_released = true;
                this->release.set_value();
            }
        }

      private:
        std::promise<void> release;
        bool is_released = false;
    };

    TaskVoid Store(SDEngine::Task<SaveResult> task, Slot out)
    {
        *out = co_await task;
    }

    [[nodiscard]] Slot Watch(SDEngine::Task<SaveResult> task)
    {
        Slot slot = std::make_shared<std::optional<SaveResult>>();
        Store(std::move(task), slot).Forget();
        return slot;
    }

    [[nodiscard]] Slot WriteCount(std::string name, int32_t count, int32_t version = 1)
    {
        return Watch(SaveFile::WriteAsync(std::move(name), SaCount{count}, version));
    }

    // WriteAsync の続きは RunTiming だけが再開するので、フレームを回しながら待つ。
    void WaitAll(TaskScheduler& scheduler, const std::vector<Slot>& slots)
    {
        PumpMainThreadUntil(scheduler, [&]() {
            RunFrame(scheduler);
            return std::ranges::all_of(slots, [](const Slot& slot) { return slot->has_value(); });
        });
    }

    [[nodiscard]] bool Succeeded(const Slot& slot)
    {
        return slot->has_value() && (*slot)->has_value();
    }

    [[nodiscard]] std::optional<SaveErrorCode> ErrorOf(const Slot& slot)
    {
        if (!slot->has_value() || (*slot)->has_value())
        {
            return std::nullopt;
        }
        return (*slot)->error().code;
    }

    // ファイルの data.count。読めなければ -1。
    [[nodiscard]] int32_t CountIn(const std::filesystem::path& path)
    {
        const auto json = nlohmann::json::parse(ReadAllBytes(path), nullptr, false);
        if (!json.is_object() || !json.contains("data") || !json["data"].contains("count") ||
            !json["data"]["count"].is_number_integer())
        {
            return -1;
        }
        return json["data"]["count"].get<int32_t>();
    }

    [[nodiscard]] int32_t ReadCount(std::string_view name)
    {
        const auto save = SaveFile::Read<SaCount>(name);
        return save ? save->value.count : -1;
    }

    [[nodiscard]] std::chrono::sys_seconds NowInSeconds()
    {
        return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    }

    [[nodiscard]] bool Contains(std::string_view text, std::string_view part)
    {
        return text.find(part) != std::string_view::npos;
    }

    [[nodiscard]] double ToMilliseconds(std::chrono::steady_clock::duration duration)
    {
        return std::chrono::duration<double, std::milli>(duration).count();
    }

    struct ChainState
    {
        bool is_resumed = false;
        bool is_on_main_thread = false;
        std::optional<SaveResult> second;
    };

    TaskVoid WriteTwice(std::shared_ptr<ChainState> state)
    {
        const SaveResult first = co_await SaveFile::WriteAsync("slot", SaCount{1});
        state->is_resumed = true;
        state->is_on_main_thread = first.has_value() && TaskScheduler::GetCurrent().IsMainThread();
        state->second = co_await SaveFile::WriteAsync("slot", SaCount{2});
    }
}

TEST_CASE("SaveFile async: the value at the call is written")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    WorkerBlock block(scheduler);
    SaAll value{.count = 3, .name = "勇者", .numbers = {7, 8, 9}};
    const SaAll expected = value;

    const Slot result = Watch(SaveFile::WriteAsync("slot", value));
    value.count = 4;
    value.name = "changed";
    value.numbers.clear();
    block.Release();
    WaitAll(scheduler, {result});

    CHECK(Succeeded(result));
    const auto save = SaveFile::Read<SaAll>("slot");
    REQUIRE(save.has_value());
    CHECK(save->value == expected);
}

TEST_CASE("SaveFile async: the folder and the time are those of the call")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    const TemporaryDirectory other;
    WorkerBlock block(scheduler);
    const std::filesystem::path original = Application::GetPersistentDataPath();

    const auto before = NowInSeconds();
    const Slot result = WriteCount("slot", 5);
    const auto after = NowInSeconds();
    SDEngine::Scene::SetPersistentDataPath(other.GetPath());
    // ワーカーで時刻を決める実装では、saved_at が after を超える。
    while (NowInSeconds() < after + std::chrono::seconds(1))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    block.Release();
    WaitAll(scheduler, {result});
    SDEngine::Scene::SetPersistentDataPath(original);

    CHECK(Succeeded(result));
    CHECK(std::filesystem::exists(guard.GetFile("slot")));
    CHECK_FALSE(std::filesystem::exists(other.GetPath() / "Saves"));
    const auto save = SaveFile::Read<SaCount>("slot");
    REQUIRE(save.has_value());
    CHECK(save->value.count == 5);
    CHECK(save->saved_at >= before);
    CHECK(save->saved_at <= after);
}

TEST_CASE("SaveFile async: the last of many writes remains")
{
    for (const bool is_blocked : {true, false})
    {
        CAPTURE(is_blocked);
        TaskScheduler scheduler;
        const SaveFileGuard guard;
        std::optional<WorkerBlock> block;
        if (is_blocked)
        {
            block.emplace(scheduler);
        }

        std::vector<Slot> results;
        for (int32_t count = 1; count <= 20; ++count)
        {
            results.push_back(WriteCount("slot", count));
        }
        block.reset();
        WaitAll(scheduler, results);

        CHECK(std::ranges::all_of(results, Succeeded));
        CHECK(CountIn(guard.GetFile("slot")) == 20);
        CHECK(CountIn(guard.GetBackup("slot")) == 19);
    }
}

TEST_CASE("SaveFile async: the backup follows the rules of Write")
{
    for (const int32_t current_version : {1, 2})
    {
        CAPTURE(current_version);
        TaskScheduler scheduler;
        const SaveFileGuard guard;
        REQUIRE(SaveFile::Write("slot", SaCount{1}).has_value());
        REQUIRE(SaveFile::Write("slot", SaCount{1}).has_value());
        // 版が同じで種類が違えば壊れたファイル。版が違えば、前の構造体で読めるファイル。
        WriteTextFile(guard.GetFile("slot"),
                      std::format(R"({{"version":{},"savedAt":0,"data":{{"count":"text"}}}})", current_version));
        const std::string previous_current = ReadAllBytes(guard.GetFile("slot"));
        const std::string previous_backup = ReadAllBytes(guard.GetBackup("slot"));
        REQUIRE_FALSE(previous_current.empty());
        REQUIRE(CountIn(guard.GetBackup("slot")) == 1);
        LogCapture logs;

        const Slot result = WriteCount("slot", 2);
        WaitAll(scheduler, {result});

        CHECK(Succeeded(result));
        logs.CheckCounts(0, 0);
        CHECK(CountIn(guard.GetFile("slot")) == 2);
        CHECK(ReadAllBytes(guard.GetBackup("slot")) == (current_version == 1 ? previous_backup : previous_current));
    }
}

TEST_CASE("SaveFile async: calls keep their order with sync calls")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    WorkerBlock block(scheduler);

    const Slot first = WriteCount("slot", 1);
    REQUIRE(SaveFile::Write("slot", SaCount{2}).has_value());
    CHECK(CountIn(guard.GetFile("slot")) == 2);
    CHECK(CountIn(guard.GetBackup("slot")) == 1);

    const Slot third = WriteCount("slot", 3);
    CHECK(ReadCount("slot") == 3);

    const Slot fourth = WriteCount("slot", 4);
    CHECK(SaveFile::Delete("slot").has_value());
    CHECK_FALSE(SaveFile::Exists("slot"));

    block.Release();
    WaitAll(scheduler, {first, third, fourth});
    CHECK(Succeeded(first));
    CHECK(Succeeded(third));
    CHECK(Succeeded(fourth));
    CHECK_FALSE(SaveFile::Exists("slot"));
}

TEST_CASE("SaveFile async: a scene switch does not stop the write")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.RunFrame();
    const SaveFileGuard guard;
    std::optional<WorkerBlock> block;
    Slot result;
    fixture.on_stage[static_cast<size_t>(FrameTiming::Simulation)] = [&](SDEngine::Scene::SystemContext& context) {
        if (result == nullptr)
        {
            context.scene_manager->LoadScene("B");
            block.emplace(fixture.scheduler);
            result = WriteCount("slot", 6);
        }
    };

    fixture.RunFrame();
    fixture.RunFrame();
    REQUIRE(result != nullptr);
    CHECK(fixture.scene.GetEntityCount() == SDEngine::Tests::SCENE_B_COUNT);
    CHECK_FALSE(result->has_value());

    block->Release();
    PumpMainThreadUntil(fixture.scheduler, [&]() {
        fixture.RunFrame();
        return result->has_value();
    });
    CHECK(Succeeded(result));
    CHECK(fixture.scene.GetEntityCount() == SDEngine::Tests::SCENE_B_COUNT);
    CHECK(ReadCount("slot") == 6);
}

TEST_CASE("SaveFile async: closing waits for the writes")
{
    TaskScheduler scheduler;
    const PlayerPrefsGuard guard;
    const TemporaryDirectory directory;
    WorkerBlock block(scheduler);
    CommandLineOptions options;
    options.persistent_data_dir = directory.GetPath() / "data";
    std::vector<Slot> results;
    {
        const PersistentDataScope scope(options);
        for (const char* name : {"a", "b", "c"})
        {
            results.push_back(WriteCount(name, 1));
        }
        PlayerPrefs::SetInt("key", 1);
    }

    const std::filesystem::path folder = *options.persistent_data_dir;
    CHECK(std::filesystem::exists(folder / "Saves" / "a.json"));
    CHECK(std::filesystem::exists(folder / "Saves" / "b.json"));
    CHECK(std::filesystem::exists(folder / "Saves" / "c.json"));
    CHECK(std::filesystem::exists(folder / "PlayerPrefs.json"));
}

TEST_CASE("SaveFile async: closing writes the saves before PlayerPrefs")
{
    TaskScheduler scheduler;
    const PlayerPrefsGuard guard;
    REQUIRE(SaveFile::Write("slot", SaCount{1}).has_value());
    PlayerPrefs::SetInt("key", 1);
    REQUIRE(PlayerPrefs::Save().has_value());
    WorkerBlock block(scheduler);
    // 読めるが、置き換えられない形。どちらの書き込みも失敗し、ログの順で、書いた順が分かる。
    const HeldFile held_save(guard.GetPath() / "Saves" / "slot.json", FILE_SHARE_READ);
    const HeldFile held_prefs(guard.GetPath() / "PlayerPrefs.json", FILE_SHARE_READ);
    REQUIRE(held_save.IsOpen());
    REQUIRE(held_prefs.IsOpen());
    LogCapture logs;
    CommandLineOptions options;
    options.persistent_data_dir = guard.GetPath();
    Slot result;
    {
        const PersistentDataScope scope(options);
        result = WriteCount("slot", 2);
        PlayerPrefs::SetInt("key", 2);
    }

    const std::scoped_lock lock(logs.mutex);
    REQUIRE(logs.errors.size() == 2);
    CHECK(Contains(logs.errors[0], "slot"));
    CHECK(Contains(logs.errors[1], "PlayerPrefs を保存できない"));
}

TEST_CASE("SaveFile async: closing removes the temporary folder after the saves")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    WorkerBlock block(scheduler);
    SDEngine::Scene::SetPersistentDataPath({});
    std::filesystem::path path;
    Slot result;
    {
        const PersistentDataScope scope{CommandLineOptions{}};
        path = Application::GetPersistentDataPath();
        REQUIRE(std::filesystem::is_directory(path));
        result = WriteCount("slot", 1);
    }

    CHECK_FALSE(std::filesystem::exists(path));
}

TEST_CASE("SaveFile async: closing waits for a write in progress")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    REQUIRE(SaveFile::Write("slot", SaCount{1}).has_value());
    REQUIRE_FALSE(std::filesystem::exists(guard.GetBackup("slot")));

    // 途中で抜けても参照が切れないように、合図は read_value が持つ。
    const auto started = std::make_shared<std::promise<void>>();
    std::future<void> is_started = started->get_future();
    const SaCount value{2};
    const auto task = SDEngine::Scene::Detail::WriteSaveAsync(
        "slot", ReflectStructInfo(&value), std::make_shared<const SaCount>(value), 1,
        [started](const nlohmann::json& data) {
            started->set_value();
            // FlushSaveFiles がメインスレッドを止めるので、合図でなく時間で終わる。
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            return SDEngine::Scene::Detail::CheckSaveValue<SaCount>(data);
        });
    REQUIRE(is_started.wait_for(std::chrono::seconds(10)) == std::future_status::ready);

    FlushSaveFiles();

    CHECK(std::filesystem::exists(guard.GetBackup("slot")));
    std::filesystem::path temporary = guard.GetFile("slot");
    temporary += std::format(L".{}.tmp", GetCurrentProcessId());
    CHECK_FALSE(std::filesystem::exists(temporary));
    CHECK(ReadCount("slot") == 2);
}

TEST_CASE("SaveFile async: a dropped task still writes")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    WorkerBlock block(scheduler);
    {
        const auto task = SaveFile::WriteAsync("slot", SaCount{8});
    }

    FlushSaveFiles();

    CHECK(CountIn(guard.GetFile("slot")) == 8);
    CHECK(ReadCount("slot") == 8);
}

TEST_CASE("SaveFile async: waiting code resumes on the main thread after the flush")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    WorkerBlock block(scheduler);
    const auto state = std::make_shared<ChainState>();
    WriteTwice(state).Forget();

    FlushSaveFiles();
    CHECK(CountIn(guard.GetFile("slot")) == 1);
    CHECK_FALSE(state->is_resumed);

    RunFrame(scheduler);
    CHECK(state->is_resumed);
    CHECK(state->is_on_main_thread);

    block.Release();
    PumpMainThreadUntil(scheduler, [&]() {
        RunFrame(scheduler);
        return state->second.has_value();
    });
    CHECK(state->second->has_value());
    CHECK(ReadCount("slot") == 2);
}

TEST_CASE("SaveFile async: failures are returned")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    LogCapture logs;

    Slot result = WriteCount("a/b", 1);
    WaitAll(scheduler, {result});
    CHECK(ErrorOf(result) == SaveErrorCode::InvalidName);
    logs.CheckCounts(0, 1);

    result = Watch(SaveFile::WriteAsync("slot", SaReal{std::numeric_limits<float>::quiet_NaN()}));
    WaitAll(scheduler, {result});
    CHECK(ErrorOf(result) == SaveErrorCode::BadValue);
    logs.CheckCounts(0, 1);

    REQUIRE(SaveFile::Write("held", SaCount{1}).has_value());
    {
        const HeldFile held(guard.GetFile("held"), FILE_SHARE_READ);
        REQUIRE(held.IsOpen());
        result = WriteCount("held", 2);
        WaitAll(scheduler, {result});
        CHECK(ErrorOf(result) == SaveErrorCode::Io);
        logs.CheckCounts(0, 1);
    }

    result = WriteCount("held", 3);
    WaitAll(scheduler, {result});
    CHECK(Succeeded(result));
    logs.CheckCounts(0, 0);
    CHECK(ReadCount("held") == 3);
}

TEST_CASE("SaveFile async: an exception that is not std::exception is returned as a failure")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    LogCapture logs;

    // 同じ版のファイルがあるときだけ、書く前に前の値を読み、既定のコンストラクタが動く。
    SaThrowing value;
    value.count = 1;
    REQUIRE(SaveFile::Write("slot", value).has_value());

    value.count = 2;
    throws_on_construction = true;
    Slot result = Watch(SaveFile::WriteAsync("slot", value));
    WaitAll(scheduler, {result});
    throws_on_construction = false;
    CHECK(ErrorOf(result) == SaveErrorCode::Io);
    logs.CheckCounts(0, 1);
    CHECK(CountIn(guard.GetFile("slot")) == 1);

    value.count = 3;
    result = Watch(SaveFile::WriteAsync("slot", value));
    WaitAll(scheduler, {result});
    CHECK(Succeeded(result));

    value.count = 4;
    const auto dropped = SaveFile::WriteAsync("slot", value);
    FlushSaveFiles();
    CHECK(ReadCount("slot") == 4);
}

TEST_CASE("SaveFile async: the frame time of a 10 MB save")
{
    TaskScheduler scheduler;
    const SaveFileGuard guard;
    const SaText value{std::string(10ull * 1024 * 1024, 'a')};

    const auto call_start = std::chrono::steady_clock::now();
    const Slot result = Watch(SaveFile::WriteAsync("big", value));
    const auto call_time = std::chrono::steady_clock::now() - call_start;

    std::chrono::steady_clock::duration longest_frame{};
    uint32_t frame_count = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!result->has_value())
    {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        const auto frame_start = std::chrono::steady_clock::now();
        RunFrame(scheduler);
        longest_frame = std::max(longest_frame, std::chrono::steady_clock::now() - frame_start);
        ++frame_count;
    }
    REQUIRE(Succeeded(result));
    const auto save = SaveFile::Read<SaText>("big");
    REQUIRE(save.has_value());
    CHECK(save->value.text == value.text);

    const auto write_start = std::chrono::steady_clock::now();
    REQUIRE(SaveFile::Write("big sync", value).has_value());
    const auto write_time = std::chrono::steady_clock::now() - write_start;

    MESSAGE(std::format("10 MB: WriteAsync を呼んだ時間 {:.3f} ms、いちばん長いフレーム {:.3f} ms（{} フレーム）、"
                        "Write {:.3f} ms",
                        ToMilliseconds(call_time), ToMilliseconds(longest_frame), frame_count,
                        ToMilliseconds(write_time)));
}

#include "pch.h"
#include "Core/TaskScheduler.h"

#include <optional>

#include "Core/Assert.h"
#include "Core/Task.h"

namespace SDEngine
{
    std::atomic<int64_t> Detail::live_task_frame_count = 0;

    Detail::ContinuationDestructionReason& Detail::CurrentContinuationDestructionReason() noexcept
    {
        thread_local ContinuationDestructionReason reason = ContinuationDestructionReason::SourceAbandoned;
        return reason;
    }

    namespace
    {
        std::atomic<TaskScheduler*> current_scheduler = nullptr;

        // 続きの持ち主は列だけなので、再開しないで捨てるときは destroy する。
        // 待たれている Task なら、待っている側のフレームも破棄する。
        // 実行中で持ち主が生きている Task は、キャンセルで終えて持ち主に任せる。
        void DestroyAll(std::vector<Detail::QueuedContinuation>& continuations)
        {
            for (const Detail::QueuedContinuation& continuation : continuations)
            {
                continuation.Destroy(Detail::ContinuationDestructionReason::SchedulerStopped);
            }
            continuations.clear();
        }

        // 段階や切り替えの列で続きを再開しているあいだ、running を真にする。
        class RunningScope
        {
          public:
            explicit RunningScope(std::atomic<bool>& running_flag) noexcept
                : running(running_flag), previous(running_flag.exchange(true, std::memory_order_relaxed))
            {
            }

            ~RunningScope()
            {
                this->running.store(this->previous, std::memory_order_relaxed);
            }

            RunningScope(const RunningScope&) = delete;
            RunningScope& operator=(const RunningScope&) = delete;

          private:
            std::atomic<bool>& running;
            bool previous;
        };

        bool IsReady(Detail::TimingWaiter& waiter, uint64_t frame_count,
                     std::optional<std::chrono::steady_clock::time_point>& now)
        {
            // 止められたら、時間や条件を待たずに再開する（条件の関数も呼ばない）。
            if (waiter.stop_token.stop_requested())
            {
                return true;
            }
            if (frame_count < waiter.ready_frame)
            {
                return false;
            }
            if (waiter.deadline != std::chrono::steady_clock::time_point::min())
            {
                if (!now.has_value())
                {
                    now = std::chrono::steady_clock::now();
                }
                if (*now < waiter.deadline)
                {
                    return false;
                }
            }
            return waiter.condition == nullptr || waiter.condition(waiter);
        }
    }

    namespace Detail
    {
        std::chrono::steady_clock::time_point CalculateDeadline(std::chrono::nanoseconds duration)
        {
            const auto now = std::chrono::steady_clock::now();
            if (duration <= std::chrono::nanoseconds::zero())
            {
                return now;
            }
            const auto remaining = std::chrono::steady_clock::time_point::max() - now;
            if (duration >= remaining)
            {
                return std::chrono::steady_clock::time_point::max();
            }
            return now + duration;
        }
    }

    TaskScheduler::TaskScheduler()
        : main_thread_id(std::this_thread::get_id()), thread_pool(Detail::CalculateWorkerCount(Detail::GetCoreCount()))
    {
        constexpr uint32_t QUEUE_CAPACITY = 256;
        for (TimingState& state : this->timing_states)
        {
            state.pending_switches.reserve(QUEUE_CAPACITY);
            state.running_switches.reserve(QUEUE_CAPACITY);
            state.pending_waiters.reserve(QUEUE_CAPACITY);
            state.running_waiters.reserve(QUEUE_CAPACITY);
        }

        TaskScheduler* expected = nullptr;
        Check(current_scheduler.compare_exchange_strong(expected, this), "TaskScheduler を同時に 2 つ作った");
    }

    TaskScheduler::~TaskScheduler()
    {
        // ワーカーが再開した続きが GetCurrent() を呼べるよう、ワーカーが止まってから外す。
        this->thread_pool.Stop();
        current_scheduler.store(nullptr);

        // 待ち受けは破棄するフレームの中にあるので、先に続きだけを取り出してから破棄する。
        std::vector<Detail::QueuedContinuation> waiting;
        for (TimingState& state : this->timing_states)
        {
            for (const Detail::TimingWaiter* waiter : state.pending_waiters)
            {
                waiting.push_back(waiter->continuation);
            }
            for (const Detail::TimingWaiter* waiter : state.running_waiters)
            {
                waiting.push_back(waiter->continuation);
            }
            state.pending_waiters.clear();
            state.running_waiters.clear();
        }
        DestroyAll(waiting);

        for (TimingState& state : this->timing_states)
        {
            DestroyAll(state.pending_switches);
            DestroyAll(state.running_switches);
        }
    }

    TaskScheduler& TaskScheduler::GetCurrent()
    {
        TaskScheduler* scheduler = current_scheduler.load();
        Check(scheduler != nullptr, "TaskScheduler を作る前に、スレッドの切り替えを使った");
        return *scheduler;
    }

    void TaskScheduler::BeginFrame()
    {
        Check(this->IsMainThread(), "BeginFrame をメインスレッド以外で呼んだ");
        std::lock_guard lock(this->state_mutex);
        ++this->frame_count;
        for (TimingState& state : this->timing_states)
        {
            state.has_run = false;
        }
    }

    void TaskScheduler::RunTiming(FrameTiming timing)
    {
        Check(this->IsMainThread(), "RunTiming をメインスレッド以外で呼んだ");
        const RunningScope running_scope(this->running_continuations);
        TimingState& state = this->timing_states[static_cast<uint32_t>(timing)];
        uint64_t frame = 0;
        {
            std::lock_guard lock(this->state_mutex);
            state.has_run = true;
            frame = this->frame_count;
            // 再開した続きが積む分は、空にした pending に入り、次の回で扱う。
            state.pending_switches.swap(state.running_switches);
            state.pending_waiters.swap(state.running_waiters);
        }

        for (const Detail::QueuedContinuation& continuation : state.running_switches)
        {
            continuation.handle.resume();
        }
        state.running_switches.clear();

        // 再開すると待ち受けのフレームが消えることがあるので、再開したあとは waiter に触らない。
        std::optional<std::chrono::steady_clock::time_point> now;
        uint32_t kept_count = 0;
        const uint32_t waiter_count = static_cast<uint32_t>(state.running_waiters.size());
        for (uint32_t index = 0; index < waiter_count; ++index)
        {
            Detail::TimingWaiter* waiter = state.running_waiters[index];
            if (IsReady(*waiter, frame, now))
            {
                waiter->continuation.handle.resume();
            }
            else
            {
                state.running_waiters[kept_count] = waiter;
                ++kept_count;
            }
        }
        state.running_waiters.resize(kept_count);

        // 待ちきれなかった分は、新しく登録された分より前に戻す（登録の順を保つ）。
        std::lock_guard lock(this->state_mutex);
        state.pending_waiters.insert(state.pending_waiters.begin(), state.running_waiters.begin(),
                                     state.running_waiters.end());
        state.running_waiters.clear();
    }

    void TaskScheduler::RunMainThreadQueue()
    {
        Check(this->IsMainThread(), "RunMainThreadQueue をメインスレッド以外で呼んだ");
        const RunningScope running_scope(this->running_continuations);
        {
            std::lock_guard lock(this->state_mutex);
            for (TimingState& state : this->timing_states)
            {
                state.pending_switches.swap(state.running_switches);
            }
        }
        // 再開した続きが、また SwitchToMainThread() で積んでもよい（次の回で再開する）。
        for (TimingState& state : this->timing_states)
        {
            for (const Detail::QueuedContinuation& continuation : state.running_switches)
            {
                continuation.handle.resume();
            }
            state.running_switches.clear();
        }
    }

    uint64_t TaskScheduler::GetFrameCount() const
    {
        std::lock_guard lock(this->state_mutex);
        return this->frame_count;
    }

    bool TaskScheduler::HasRunTiming(FrameTiming timing) const
    {
        std::lock_guard lock(this->state_mutex);
        return this->timing_states[static_cast<uint32_t>(timing)].has_run;
    }

    void TaskScheduler::EnqueueToThreadPool(Detail::QueuedContinuation continuation)
    {
        this->thread_pool.Enqueue(continuation);
    }

    void TaskScheduler::EnqueueToMainThread(Detail::QueuedContinuation continuation, FrameTiming timing)
    {
        std::lock_guard lock(this->state_mutex);
        this->timing_states[static_cast<uint32_t>(timing)].pending_switches.push_back(continuation);
    }

    void TaskScheduler::EnqueueWaiter(Detail::TimingWaiter& waiter, uint32_t frame_delay)
    {
        // 列につないだあとは、メインスレッドが再開して waiter を消すかもしれないので、触らない。
        std::lock_guard lock(this->state_mutex);
        TimingState& state = this->timing_states[static_cast<uint32_t>(waiter.timing)];
        waiter.ready_frame = this->frame_count + frame_delay;
        if (frame_delay == 0 && state.has_run)
        {
            ++waiter.ready_frame;
        }
        state.pending_waiters.push_back(&waiter);
    }

    bool TaskScheduler::IsRunningContinuations() const noexcept
    {
        return this->running_continuations.load(std::memory_order_relaxed);
    }

    bool TaskScheduler::IsMainThread() const noexcept
    {
        return std::this_thread::get_id() == this->main_thread_id;
    }

    uint32_t TaskScheduler::GetWorkerCount() const noexcept
    {
        return this->thread_pool.GetWorkerCount();
    }

    bool TaskScheduler::IsWorkerThread(std::thread::id thread_id) const
    {
        return this->thread_pool.IsWorkerThread(thread_id);
    }
}

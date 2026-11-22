#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <coroutine>
#include <cstdint>
#include <mutex>
#include <stop_token>
#include <thread>
#include <vector>

#include "Core/FrameTiming.h"
#include "Core/ThreadPool.h"

namespace SDEngine
{
    namespace Detail
    {
        // 段階で再開するのを待つ側の情報。コルーチンのフレームの中（待ち受けの型）に置き、段階の列にはこれへの参照だけをつなぐ。
        // 待つたびにヒープを確保しないため（D-ENG-37）。列につないだら、フレームが消えるまで動かさない。
        struct TimingWaiter
        {
            QueuedContinuation continuation;
            FrameTiming timing = FrameTiming::Simulation;
            // フレーム数がこの値以上になるまで再開しない。
            uint64_t ready_frame = 0;
            // この時刻より前には再開しない。
            std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::min();
            // 無いときは常に真とみなす。メインスレッドで、段階を回すときに評価する。
            bool (*condition)(TimingWaiter& waiter) = nullptr;
            // 止められたら、時間や条件を待たずに再開する。再開した側が OperationCanceledException を投げる（D-ENG-55）。
            std::stop_token stop_token;
        };

        // 今から duration 後の時刻。桁あふれしないよう、上限で止める。
        [[nodiscard]] std::chrono::steady_clock::time_point CalculateDeadline(std::chrono::nanoseconds duration);
    }

    // スレッドプールと、メインスレッドで再開する続きの列（段階ごと）を持つ RAII のオブジェクト（D-ENG-55）。
    // 作ったスレッドがメインスレッドになり、作ると「今のスケジューラ」になる。Async の関数はそれを使う。
    // 同時に 2 つは作れない（Check で止める）。破棄でワーカーを止めて待ち、列に残った続きは再開せずに破棄する。
    // その続きを co_await で待っているコルーチンのフレームも、つながりをたどって再開せずに破棄する（D-ENG-64）。
    // ただし実行中の Task<T> で持ち主がまだ生きているときは破棄せず、
    // OperationCanceledException を入れて終わった状態にし、後始末は持ち主に任せる（D-ENG-65）。
    // 段階（FrameTiming）ごとに、スレッドの切り替えの列と、フレームや時間や条件を待つ列を持つ。
    class TaskScheduler
    {
      public:
        TaskScheduler();
        TaskScheduler(const TaskScheduler&) = delete;
        TaskScheduler& operator=(const TaskScheduler&) = delete;

        ~TaskScheduler();

        // 今のスケジューラ。無いときはプログラムのバグなので Check で止める。
        [[nodiscard]] static TaskScheduler& GetCurrent();

        // メインスレッドで、フレームの最初に 1 回呼ぶ。フレーム数を 1 つ進め、段階を回した印を下ろす。
        void BeginFrame();

        // メインスレッドで呼ぶ。その段階で再開する続きをまとめて再開する（指定した段階のシステムを実行する前に呼ぶ）。
        // 再開した続きが同じ段階の待ちをまた登録しても、今回の呼び出しでは再開せず、次のその段階で再開する。
        void RunTiming(FrameTiming timing);

        // メインスレッドで呼ぶ。すべての段階の、スレッドの切り替えの列だけを回す。待ちの列とフレーム数は進めない。
        // 毎フレーム回すので、2 本の列を入れ替えて使い回し、定常状態で確保しない（D-ENG-37）。
        void RunMainThreadQueue();

        [[nodiscard]] uint64_t GetFrameCount() const;
        [[nodiscard]] bool HasRunTiming(FrameTiming timing) const;

        void EnqueueToThreadPool(Detail::QueuedContinuation continuation);
        void EnqueueToMainThread(Detail::QueuedContinuation continuation, FrameTiming timing);

        // どのスレッドからでも呼べる。frame_delay が 0 のときは、その段階をまだ回していなければ今のフレームで、
        // 回したあとなら次のフレームで再開する。1 以上のときは、呼んだフレームから数えて frame_delay 回目の
        // BeginFrame() のあと（D-ENG-55）。waiter は再開されるか破棄されるまで、動かさず消さない。
        void EnqueueWaiter(Detail::TimingWaiter& waiter, uint32_t frame_delay);

        // メインスレッドが RunTiming() か RunMainThreadQueue() の中で、続きを再開しているあいだ真になる。
        // この中から SyncWait を呼ぶと、列を入れ子で回して壊れるので、SyncWait が確かめる（D-ENG-55）。
        [[nodiscard]] bool IsRunningContinuations() const noexcept;

        [[nodiscard]] bool IsMainThread() const noexcept;
        [[nodiscard]] uint32_t GetWorkerCount() const noexcept;
        [[nodiscard]] bool IsWorkerThread(std::thread::id thread_id) const;

      private:
        struct TimingState
        {
            std::vector<Detail::QueuedContinuation> pending_switches;
            std::vector<Detail::QueuedContinuation> running_switches;
            std::vector<Detail::TimingWaiter*> pending_waiters;
            std::vector<Detail::TimingWaiter*> running_waiters;
            bool has_run = false;
        };

        std::thread::id main_thread_id;
        ThreadPool thread_pool;
        // timing_states と frame_count を守る。続きの再開は、ロックを外してから行う。
        mutable std::mutex state_mutex;
        std::array<TimingState, FRAME_TIMING_COUNT> timing_states;
        uint64_t frame_count = 0;
        std::atomic<bool> running_continuations = false;
    };
}

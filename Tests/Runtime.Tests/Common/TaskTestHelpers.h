#pragma once

#include <functional>

namespace SDEngine
{
    class TaskScheduler;
}

namespace SDEngine::Tests
{
    // condition が真になるまで、メインスレッドの列を回す。5 秒で終わらなければ、テストを失敗にして止める
    // （再開されない続きがあっても、テスト全体が止まらないように）。
    void PumpMainThreadUntil(SDEngine::TaskScheduler& scheduler, const std::function<bool()>& condition);

    // 1 フレームを回す。BeginFrame() のあと、4 つの段階を順に 1 回ずつ RunTiming() する。
    void RunFrame(SDEngine::TaskScheduler& scheduler);
}

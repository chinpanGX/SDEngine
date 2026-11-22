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
}

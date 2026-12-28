#pragma once

namespace SDEngine::Scene
{
    // 子孫の UI を、自分の四角で切り取る。自分の Image は切り取らない。
    // 切り取るのは、軸に平行な四角だけ。四角は、枠の左下と右上の 2 つの角から作る。
    // そのため、回転した枠では見える範囲が枠より狭くなり、90 度では子孫が出ない。
    struct RectMask2D
    {
        bool enabled = true;
    };
}

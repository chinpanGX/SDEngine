#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "Core/FrameTiming.h"
#include "Core/Result.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    // 起動時の失敗。どのシステムが、何を指定したせいで失敗したかを持つ。
    struct ScheduleError
    {
        enum class Kind : uint8_t
        {
            DuplicateName,
            MissingTarget,
            TargetInOtherStage,
            Cycle,
        };

        Kind kind = Kind::Cycle;
        std::string system;
        // 指定先のシステム名。循環では、循環の中で system の前に来るはずのシステム名。
        std::string target;
        std::string message;
    };

    // 段階ごとの実行順。
    class SystemSchedule
    {
      public:
        [[nodiscard]] std::span<const SystemDesc> GetSystems(FrameTiming timing) const;
        [[nodiscard]] std::vector<std::string> GetOrder(FrameTiming timing) const;

      private:
        friend Result<SystemSchedule, ScheduleError> BuildSchedule(std::span<const SystemDesc> systems);

        std::array<std::vector<SystemDesc>, FRAME_TIMING_COUNT> stages;
    };

    // 段階ごとに、前後の指定で並べる。指定で決まらない順番は名前の辞書順にする（登録順は使わない）。
    // 指定で決まらないものの中では、runs_first のシステムを最初に、runs_last のシステムを最後に置く。
    [[nodiscard]] Result<SystemSchedule, ScheduleError> BuildSchedule(std::span<const SystemDesc> systems);
}

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "Core/FrameTiming.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Tests
{
    // 実行順のテストが使う、表の 1 行。
    [[nodiscard]] inline Scene::SystemDesc MakeDesc(std::string_view name, FrameTiming timing,
                                                    std::function<std::unique_ptr<Scene::ISystem>()> factory,
                                                    Scene::SystemOptions options)
    {
        Scene::SystemDesc desc;
        desc.name = std::string(name);
        desc.timing = timing;
        desc.before = std::move(options.before);
        desc.after = std::move(options.after);
        desc.run_mode = options.run_mode;
        desc.runs_first = options.runs_first;
        desc.runs_last = options.runs_last;
        desc.factory = std::move(factory);
        return desc;
    }
}

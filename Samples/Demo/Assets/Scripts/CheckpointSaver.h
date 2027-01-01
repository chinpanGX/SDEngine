#pragma once

#include <string>
#include <vector>

#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // セーブの中身。
    struct CheckpointData
    {
        Vector3 position;
        // 集めた物。数は、この長さ。数だけを残すと、次の起動で同じ物をもう一度数えてしまう。
        std::vector<EntityRef> collected;
    };

    [[nodiscard]] const StructInfo& ReflectStructInfo(const CheckpointData*);

    // 集めるたびに進み具合を保存し、次の起動で続きから始める見本。
    // 読むのは CheckpointLoadSystem、集めて保存するのは CheckpointSaveSystem。
    struct CheckpointSaver
    {
        // セーブの名前。
        std::string save_name = "Checkpoint";
        // 下の 2 つは、型情報には載せない（シーンに保存しない）。
        bool is_loaded = false;
        CheckpointData progress;
    };
}

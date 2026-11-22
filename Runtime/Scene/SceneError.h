#pragma once

namespace SDEngine::Scene
{
    // 値の名前は、21_通信と同期 §3.4 の ack の rejected のコードに合わせる（FR-EDT-03 で足していく）。
    enum class SceneError
    {
        DuplicateGuid,
        UnknownEntity,
        HierarchyCycle,
    };
}

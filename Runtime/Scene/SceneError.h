#pragma once

namespace SDEngine::Scene
{
    // 値の名前は、21_通信と同期 §3.4 の ack の rejected のコードに合わせる。
    // EpochStale は FR-EDT-14（通し番号と ack）で足す。
    enum class SceneError
    {
        DuplicateGuid,
        UnknownEntity,
        HierarchyCycle,
        // 知らない type の命令（命令を反映する EditorLink の SceneCommandApplier が返す）。
        UnknownType,
        UnknownComponent,
        UnknownField,
        BadValue,
        // 反映の途中で例外が出た、など。
        Internal,
    };
}

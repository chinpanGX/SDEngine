#pragma once

namespace SDEngine::App
{
    struct FrameContext;

    // 再生中の状態（Inspector に出す値と、Hierarchy に出す木）をエディタへ返す。エディタとつながっていなければ、
    // 何もしない。システムが頼んだエンティティの生成と削除を済ませたあとに、フレームごとに呼ぶ。
    void SendPlayStateToEditor(FrameContext& context);
} // namespace SDEngine::App

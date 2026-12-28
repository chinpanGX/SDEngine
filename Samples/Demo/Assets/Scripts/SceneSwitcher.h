#pragma once

#include <string>

namespace SDEngine::Scene
{
    // 再生中に、スペースキーか時間で、次のシーンへ切り替える見本。
    struct SceneSwitcher
    {
        // 次に読むシーンの名前。書き出すシーンの一覧に、オンで入れておく。空なら切り替えない。
        std::string next_scene;
        // 自動で切り替えるまでの秒。0 なら、スペースキーだけで切り替える。
        float wait_seconds = 0.0f;
        // 読んでからの秒。型情報には載せない（保存も Inspector の表示もしない）。
        float elapsed_seconds = 0.0f;
    };
}

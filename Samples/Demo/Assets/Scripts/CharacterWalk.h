#pragma once

namespace SDEngine::Scene
{
    // 同じエンティティの Character Controller を、再生中に歩かせる見本。動かすのは CharacterWalkSystem。
    struct CharacterWalk
    {
        // 歩く速さ（m/s）。
        float speed = 3.0f;
        // 0 なら、W、A、S、D のキーで、ワールドの Z と X に動く。
        // 0 より大きければ、ローカルの Z に歩き、この秒数ごとに向きを逆にする。キーの無い実行でも動く。
        float turn_seconds = 0.0f;
        // 歩き始めてからの秒数。型情報には載せない（保存も Inspector の表示もしない）。
        float elapsed_seconds = 0.0f;
    };
}

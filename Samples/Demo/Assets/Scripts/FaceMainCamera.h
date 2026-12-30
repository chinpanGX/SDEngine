#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // 再生中に、Main Camera へ表を向ける印。World Space の Canvas など、Transform を持つエンティティに付ける。
    // 親を持たないエンティティに付ける。ローカルの回転を、そのままワールドの回転として書くため。
    // 項目は持たない。書き込みは FaceMainCameraSystem が行う。
    struct FaceMainCamera
    {
        // 埋め草。型情報には載せない（保存も Inspector の表示もしない）。EnTT は空の型の値を持たず、
        // Entity::Get と Read が参照を返せないので、空にしない。
        uint8_t padding = 0;
    };
}

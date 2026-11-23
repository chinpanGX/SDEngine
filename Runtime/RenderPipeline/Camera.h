#pragma once

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // 位置、回転（クォータニオン）、縦の画角、near、far。視点と投影の行列を作る。
    // 左手系で、カメラは回転していないとき +Z を向く。投影は Reverse-Z（D-CNV-02）。
    struct Camera
    {
        Float3 position = {0, 0, 0};
        Float4 rotation = {0, 0, 0, 1};
        // 縦の画角（ラジアン）。
        float fov_y = 1.0471976f;
        float near_plane = 0.1f;
        float far_plane = 1000.0f;

        // eye から target を向くカメラ。
        [[nodiscard]] static Camera LookAt(const Float3& eye, const Float3& target, const Float3& up)
        {
            Camera camera;
            camera.position = eye;
            camera.rotation = MakeLookRotation({target.x - eye.x, target.y - eye.y, target.z - eye.z}, up);
            return camera;
        }

        // ワールドから視点への行列（行ベクトル: v * View）。回転の逆は転置。
        [[nodiscard]] Matrix4x4 GetViewMatrix() const
        {
            const Matrix4x4 inverse_translation =
                MakeTranslation({-this->position.x, -this->position.y, -this->position.z});
            return Multiply(inverse_translation, Transpose(MakeRotation(this->rotation)));
        }

        [[nodiscard]] Matrix4x4 GetProjectionMatrix(float aspect) const
        {
            return MakePerspectiveReverseZ(this->fov_y, aspect, this->near_plane, this->far_plane);
        }

        [[nodiscard]] Matrix4x4 GetViewProjectionMatrix(float aspect) const
        {
            return Multiply(this->GetViewMatrix(), this->GetProjectionMatrix(aspect));
        }
    };
}

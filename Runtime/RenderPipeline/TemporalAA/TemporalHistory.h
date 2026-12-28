#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::RenderPipeline
{
    // 1 つのビューの TAA の履歴。持ち主は呼ぶ側で、フレームをまたぐ。カメラを切り替えたとき、
    // Anti-aliasing を None から TAA にしたときは、呼ぶ側が valid を false にする（その最初のフレームは、
    // 現在の色をそのまま履歴に書く）。大きさが変わったときは EnsureTemporalHistory が false にする。
    struct TemporalHistory
    {
        // GPU の完了を待ってから解放する、作り直す前のテクスチャ。
        struct Retired
        {
            std::unique_ptr<RenderHardwareInterface::Texture> texture;
            uint64_t fence_value = 0;
        };

        // TAA の出力（R16G16B16A16_FLOAT）を 2 枚持ち、フレームごとに読む側と書く側を入れ替える。アルファには、
        // 書いたフレームの照明が掛けた露出の係数を入れる（次のフレームで履歴の色を今の露出に合わせる）。
        // 大きさが変わるフレームだけ作り直す（NFR-11）。
        // shortcut: 持ち主を壊すとき SRV の番号を heap に返さない。ビューを実行中に作り直すようになったら返す。
        std::array<std::unique_ptr<RenderHardwareInterface::Texture>, 2> color;
        std::vector<Retired> retired;
        uint32_t write_index = 0; // このフレームで書く側（color の添字）
        uint32_t width = 0;
        uint32_t height = 0;
        // ジッタの列の番号（フレームごとに 1 進める。GetHaltonJitter に渡す）。valid を false にするだけでは戻さない。
        uint32_t frame_index = 0;
        bool valid = false;
        // 前のフレームの履歴を、TAA ではなく SSR History Copy（AA None）が書いたか。TAA は使わずに捨てる。
        bool ssr_copy = false;

        // 今の履歴に積んだフレームの数。履歴を捨てたあとは 1 から数え直す（frame_index は戻らないので使えない）。
        uint32_t accumulated_frames = 0;

        // 履歴を書くパスを足したあとに呼ぶ。読む側と書く側を入れ替え、ジッタの列を 1 つ進める。
        void Advance() noexcept
        {
            // valid を true にする前に数える（捨てた履歴に書いたフレームが 1 枚目になる）。
            this->accumulated_frames = this->valid ? this->accumulated_frames + 1 : 1;
            this->write_index ^= 1u;
            ++this->frame_index;
            this->valid = true;
        }

        // シーンを切り替えたときに呼ぶ。作ったときの状態に戻す。ジッタの番号も戻すのは、切り替えたあとの 1 枚目を、
        // そのシーンから始めたときの 1 枚目と同じ絵にするため。テクスチャは残す（次のフレームが上書きする）。
        void Discard() noexcept
        {
            this->valid = false;
            this->ssr_copy = false;
            this->frame_index = 0;
            this->accumulated_frames = 0;
        }
    };
}

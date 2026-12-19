#pragma once

#include <cstdint>
#include <filesystem>

namespace SDEngine::RenderHardwareInterface
{
    class Device;
}

namespace SDEngine
{
    // ビジュアルテストの 1 つの項目（--visual-item <項目の JSON> --visual-images <フォルダ>）を判定する。描かない。
    // 項目の JSON の variants（Off・On・調整）ごとに、撮り手（Tests/VisualCapture）がエディタと同じ経路で撮った
    // <フォルダ>/<variant>.png を読み、1 組の画像にする。<フォルダ>/capture.json は、描いた側の Debug Layer の数。
    // 画像ごとに Tests/Images/Visual/<機能>/<項目>/<variant>.png と比べ（VRT）、組の中で、領域の値が決めた順に
    // 閾値を超えて増えるかを調べる（応答の検査）。結果は Build/visual/<機能>/<項目>.json に書く。
    // kind が editor の項目（エディタのパネルの画像）は、VRT だけを行う。応答の検査はせず、結果の response は none
    // になる。 <機能> と <項目> は、項目の JSON の親フォルダの名前と、拡張子を除いたファイル名。 戻り値は
    // ExitCode。応答の検査の FAIL、承認した画像との差、Debug Layer のメッセージは FAIL。 候補を新しく書いたときと、GPU
    // かドライバが違うとき（誤差は合否にしない）は GOLDEN_STALE。
    [[nodiscard]] int32_t RunVisualItem(RenderHardwareInterface::Device& device, const std::filesystem::path& item_path,
                                        const std::filesystem::path& images_directory);
}

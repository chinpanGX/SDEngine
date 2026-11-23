#pragma once

#include <string>

namespace SDEngine::EditorLink
{
    // MessageRegistry から protocol.json の文字列を作る（メッセージ、kind、本文のフィールド、使う enum）。
    // 同じ登録なら毎回同じバイト列になる。
    [[nodiscard]] std::string WriteProtocolJson();

    // schema.json の全体（型情報に、内蔵アセットの節 builtinAssets を足したもの）。--emit-protocol
    // とエディタとの握手のハッシュは、 どちらもこれから求める（FR-PLC-03）。
    [[nodiscard]] std::string WriteEditorSchemaJson();
}

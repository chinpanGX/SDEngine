#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "Core/Guid.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Result.h"

namespace SDEngine
{
    // digest に入れる値の正規バイト列を作る（21_通信と同期 3.4 節の digest、notes C §4.4 の bytes(value)。N-21-03）。
    // 整数と float はリトルエンディアン。C# の DigestBytes
    // と同じ並びで書く（共有のテスト用データで一致を確かめる。X-17）。
    // 毎フレームではなく、確認のときにだけ使うので、中の vector は使い回しのために Clear で空にして持つ。
    class DigestBytes
    {
      public:
        void Clear() noexcept;

        void AppendU8(uint8_t value);
        void AppendU32(uint32_t value);
        void AppendI32(int32_t value);
        void AppendI64(int64_t value);
        // ビット列をそのまま入れる（-0 はそのまま。NaN は quiet NaN の 0x7fc00000 にそろえる）。
        void AppendFloat(float value);
        // u32 の長さ + UTF-8。
        void AppendString(std::string_view value);
        // 長さを付けずに、文字をそのまま入れる（型名の区切りは呼ぶ側が AppendU8(0) で入れる）。
        void AppendRaw(std::string_view value);
        // 表記（32 桁）の順の 16 バイト。
        void AppendGuid(const Guid& value);

        // 型情報の JSON の値を、フィールドの型に従って足す。
        // bool=1B / int=int32 / int64=8B / float=4B / vec2・vec3・vec4・quat・color=float を並べる / string=長さ付き /
        // enum=int32 の値 / layerMask=u32 / ref（Entity=GUID の 16B、Asset=GUID の 16B + fileID の 8B。無参照は 0）/
        // curve=鍵の数 + 各鍵の 4 float + preInfinity と postInfinity / list=要素数 + 各要素 /
        // struct=フィールドを並べる。 JSON が型に合わないときは
        // BadValue。失敗したときは、途中まで足したままなので、呼ぶ側が捨てる。
        [[nodiscard]] Result<void, FieldError> AppendField(const FieldInfo& field, const nlohmann::json& value);

        [[nodiscard]] std::span<const std::byte> GetBytes() const noexcept;

        // GetBytes の Hash64。
        [[nodiscard]] uint64_t Hash() const noexcept;

      private:
        std::vector<std::byte> bytes;
    };

    // ドキュメントの digest: hash64(kind の長さ付き文字列 + 中身の正規バイト列)（notes C §4.4 の digest(doc)）。
    [[nodiscard]] uint64_t HashDocument(std::string_view kind, std::span<const std::byte> content);
}

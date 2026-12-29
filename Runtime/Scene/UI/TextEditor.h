#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Asset/Font/TextCaretMap.h"
#include "Core/TextBoundary.h"

namespace SDEngine::Scene
{
    // 値は、シーンのファイルに書く番号。Unity の番号に合わせてあるので、間が空いている。
    enum class InputContentType : uint32_t
    {
        Standard = 0,
        Integer = 2,
        Decimal = 3,
        Password = 7,
    };

    enum class InputLineType : uint32_t
    {
        SingleLine = 0,
        MultiLine = 2,
    };

    struct TextEditRules
    {
        // UTF-16 の単位の数。0 以下なら、上限なし。
        int32_t character_limit = 0;
        InputContentType content_type = InputContentType::Standard;
        InputLineType line_type = InputLineType::SingleLine;
        bool read_only = false;
    };

    // 文字列、カーソル、選択を持ち、編集の操作だけを行う。画面と入力の装置は知らない。
    // 位置は、どれも UTF-8 のバイトの位置。
    class TextEditor
    {
      public:
        // 履歴を消し、カーソルを終わりに置く。規則に合わない文字列も、直さずにそのまま持つ。
        void Reset(std::string new_text);
        void SetRules(const TextEditRules& new_rules) noexcept;
        [[nodiscard]] const std::string& GetText() const noexcept;
        // 選択の動く側。
        [[nodiscard]] Asset::TextCaretPosition GetCaret() const noexcept;
        // いつも begin <= end。選択が無ければ、両方ともカーソルの位置。
        [[nodiscard]] TextRange GetSelection() const noexcept;

        // 規則に合わない文字は落とし、上限で止める。1 文字も入らなければ、選択も変えない。
        void Insert(std::string_view input);
        void DeleteBackward();
        void DeleteForward();

        // extend が真なら、選択の固定側を残して、カーソルだけを動かす。
        void MoveLeft(bool extend);
        void MoveRight(bool extend);
        // map は、空か、前の文字列から作ったものでもよい。そのときは、文字列の頭か終わりに移る。
        // direction は、1 が下、-1 が上。
        void MoveVertical(const Asset::TextCaretMap& map, int32_t direction, bool extend);
        void MoveToLineStart(const Asset::TextCaretMap& map, bool extend);
        void MoveToLineEnd(const Asset::TextCaretMap& map, bool extend);
        // 終わりを超えた位置は終わりに、字の途中の位置は次の区切りに直す。
        void MoveTo(Asset::TextCaretPosition position, bool extend);
        void SelectAll();
        // Password では、語の切れ目が伏せた文字の手がかりになるので、全部を選ぶ。
        void SelectWord(uint32_t offset);

        // コピーできないときは空。
        [[nodiscard]] std::string Copy() const;
        [[nodiscard]] std::string Cut();
        void Undo();
        void Redo();

      private:
        struct Snapshot
        {
            std::string text;
            uint32_t anchor = 0;
            uint32_t caret = 0;
        };

        struct Edit
        {
            Snapshot before;
            Snapshot after;
        };

        [[nodiscard]] bool CanUse(const Asset::TextCaretMap& map) const noexcept;
        // Home と End の始点の行。
        [[nodiscard]] uint32_t FindFixedLine(const Asset::TextCaretMap& map) const noexcept;
        [[nodiscard]] Snapshot TakeSnapshot() const;
        void Restore(const Snapshot& snapshot);
        void Select(uint32_t new_anchor, uint32_t new_caret) noexcept;
        void Replace(TextRange range, std::string_view replacement);

        std::string text;
        TextEditRules rules;
        Asset::TextCaretPosition anchor;
        Asset::TextCaretPosition caret;
        // 短い行を通っても元の列に戻れるように、上下の移動を始めた横の位置を覚える。
        std::optional<float> column_x;
        std::vector<Edit> history;
        // history のうち、今の文字列に反映されている件数。これより後ろが、やり直しの分。
        uint32_t applied_count = 0;
    };
}

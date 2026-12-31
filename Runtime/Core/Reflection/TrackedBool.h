#pragma once

#include <cstdint>
#include <format>

namespace SDEngine
{
    // 最後に値が変わった時の番号を持つ bool。番号は、プロセスに 1 つの通し番号から取る。
    // 値を切って、同じフレームのうちに戻したことを、あとから見つけるために使う。
    // 制約: 部品をまるごと一時の値で 2 回置き換えて、切って戻した場合は、見つからない。
    // 例: entity.Get<BoxCollider>() = BoxCollider{.enabled = false} のあとに、同じ形で真に戻す。
    // 構築した値の番号が 0 のまま、運ばれるため。メンバに代入すれば、見つかる。
    class TrackedBool
    {
      public:
        // 番号は 0。通し番号は進めない。
        TrackedBool(bool initial = false) noexcept : value(initial)
        {
        }

        // 値と番号を、そのまま運ぶ。部品の置き場を詰め直すときに、番号を変えないため。
        TrackedBool(const TrackedBool&) = default;
        TrackedBool(TrackedBool&&) = default;
        TrackedBool& operator=(TrackedBool&&) = default;
        // 値が変わるときだけ、新しい番号を取る。コピー元の番号は使わない。
        TrackedBool& operator=(bool other) noexcept;
        TrackedBool& operator=(const TrackedBool& other) noexcept;

        operator bool() const noexcept
        {
            return this->value;
        }

        // 最後に値が変わったときの番号。構築したままなら 0。
        [[nodiscard]] uint64_t GetRevision() const noexcept
        {
            return this->revision;
        }

        // 値を変えずに、新しい番号を取る。
        void MarkChanged() noexcept;
        // 通し番号の今の値。まだ 1 つも取っていなければ 0。初めに取る番号は 1。
        [[nodiscard]] static uint64_t GetLatestRevision() noexcept;

      private:
        bool value = false;
        uint64_t revision = 0;
    };
}

// bool を書いていた std::format の呼び出しを、変えずに済むようにする。
template <> struct std::formatter<SDEngine::TrackedBool> : std::formatter<bool>
{
    template <typename Context> auto format(const SDEngine::TrackedBool& value, Context& context) const
    {
        return std::formatter<bool>::format(static_cast<bool>(value), context);
    }
};

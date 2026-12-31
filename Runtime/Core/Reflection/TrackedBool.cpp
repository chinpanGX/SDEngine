#include "pch.h"

#include "Core/Reflection/TrackedBool.h"

#include <atomic>

namespace SDEngine
{
    namespace
    {
        // ヘッダに置かない。スクリプトの DLL が、別の通し番号を持たないようにするため。
        std::atomic<uint64_t> latest_revision{0};
    }

    TrackedBool& TrackedBool::operator=(bool other) noexcept
    {
        if (this->value != other)
        {
            this->value = other;
            this->MarkChanged();
        }
        return *this;
    }

    TrackedBool& TrackedBool::operator=(const TrackedBool& other) noexcept
    {
        return *this = other.value;
    }

    void TrackedBool::MarkChanged() noexcept
    {
        this->revision = latest_revision.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    uint64_t TrackedBool::GetLatestRevision() noexcept
    {
        return latest_revision.load(std::memory_order_relaxed);
    }
}

#include "pch.h"
#include "EditorLink/LogForwarder.h"

namespace SDEngine::EditorLink
{
    LogForwarder::LogForwarder()
    {
        // 定常状態で確保しないため（D-ENG-37）、並びは先に確保する。
        this->ring.resize(MAX_ENTRIES);
    }

    void LogForwarder::Push(const LogEntry& entry) noexcept
    {
        try
        {
            const std::scoped_lock lock(this->mutex);
            if (this->count == MAX_ENTRIES)
            {
                // 一番古い 1 件を、新しいもので上書きする。
                this->ring[this->start] = entry;
                this->start = (this->start + 1) % MAX_ENTRIES;
                ++this->dropped;
            }
            else
            {
                this->ring[(this->start + this->count) % MAX_ENTRIES] = entry;
                ++this->count;
            }
        }
        catch (...)
        {
            // ログの受け手の中では例外を投げない。確保に失敗した 1 件は捨てる。
        }
    }

    void LogForwarder::MarkConnected()
    {
        const std::scoped_lock lock(this->mutex);
        this->connected = true;
    }

    LogForwardBatch LogForwarder::TakeBatch(Clock::time_point now)
    {
        LogForwardBatch batch;
        const std::scoped_lock lock(this->mutex);
        if (!this->connected || (this->count == 0 && this->dropped == 0))
        {
            return batch;
        }
        if (this->last_taken && now - *this->last_taken < MIN_INTERVAL)
        {
            return batch;
        }
        this->last_taken = now;
        batch.entries.reserve(this->count);
        for (uint32_t i = 0; i < this->count; ++i)
        {
            batch.entries.push_back(std::move(this->ring[(this->start + i) % MAX_ENTRIES]));
        }
        batch.dropped_count = this->dropped;
        this->start = 0;
        this->count = 0;
        this->dropped = 0;
        return batch;
    }
}

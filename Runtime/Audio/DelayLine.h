#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <memory>

#include "Audio/LinearRamp.h"

namespace SDEngine::Audio
{
    // 音を遅らせる入れ物。確保するのは、作るときだけ。ほかの関数は、音のスレッドが呼ぶ。
    class DelayLine
    {
      public:
        // Read に渡す遅れの上限は、frame_count - 1。channel_count は 1 か 2。
        // 1 なら値が 1 つの Write と Read を、2 なら左右の Write と Read を使う。
        DelayLine(uint32_t frame_count, uint32_t channel_count)
            : mask(std::bit_ceil(frame_count) - 1),
              samples(std::make_unique<float[]>((static_cast<size_t>(this->mask) + 1) * channel_count))
        {
        }

        // 中の音を捨てる。入れ物は 0 にしない。大きな入れ物を、音のスレッドで書かないため。
        void Reset() noexcept
        {
            this->written_frames = 0;
        }

        void Write(float left, float right) noexcept
        {
            const size_t index = static_cast<size_t>(this->position & this->mask) * 2;
            this->samples[index] = left;
            this->samples[index + 1] = right;
            ++this->position;
            this->written_frames = std::min<uint64_t>(this->written_frames + 1, static_cast<uint64_t>(this->mask) + 1);
        }

        void Write(float value) noexcept
        {
            this->samples[this->position & this->mask] = value;
            ++this->position;
            this->written_frames = std::min<uint64_t>(this->written_frames + 1, static_cast<uint64_t>(this->mask) + 1);
        }

        // delay_frames 回前に書いた値。1 以上、上限以下。Reset のあとに書いていない所は 0。
        [[nodiscard]] float Read(uint32_t delay_frames) const noexcept
        {
            return delay_frames > this->written_frames ? 0.0f
                                                       : this->samples[(this->position - delay_frames) & this->mask];
        }

        // delay_frames 回前に書いた値。1 以上、上限以下。Reset のあとに書いていない所は 0。
        void Read(uint32_t delay_frames, float& left, float& right) const noexcept
        {
            if (delay_frames > this->written_frames)
            {
                left = 0.0f;
                right = 0.0f;
                return;
            }
            const size_t index = static_cast<size_t>((this->position - delay_frames) & this->mask) * 2;
            left = this->samples[index];
            right = this->samples[index + 1];
        }

      private:
        uint32_t mask;
        std::unique_ptr<float[]> samples;
        uint32_t position = 0;
        uint64_t written_frames = 0;
    };

    // 遅れの長さを変えるときに、前の位置と新しい位置の値を混ぜ替える。急に位置を変えると、波形が飛ぶため。
    class SmoothDelay
    {
      public:
        void Snap(uint32_t delay_frames) noexcept
        {
            this->current = delay_frames;
            this->pending = delay_frames;
            this->frames_left = 0;
        }

        // 混ぜ替えのあいだに来た変更は、終わってから、いちばん新しい値だけを使う。
        // 途中で向きを変えると、3 つの位置を混ぜることになるため。
        void SetTarget(uint32_t delay_frames) noexcept
        {
            this->pending = delay_frames;
            this->StartPending();
        }

        // 1 フレーム分の値を読んで、混ぜ替えを進める。
        void Read(const DelayLine& line, float& left, float& right) noexcept
        {
            line.Read(this->current, left, right);
            if (this->frames_left == 0)
            {
                return;
            }
            float previous_left = 0.0f;
            float previous_right = 0.0f;
            line.Read(this->previous, previous_left, previous_right);
            const float old_weight = static_cast<float>(this->frames_left) / static_cast<float>(GAIN_RAMP_FRAMES);
            left = previous_left * old_weight + left * (1.0f - old_weight);
            right = previous_right * old_weight + right * (1.0f - old_weight);
            --this->frames_left;
            this->StartPending();
        }

        [[nodiscard]] float Read(const DelayLine& line) noexcept
        {
            const float value = line.Read(this->current);
            if (this->frames_left == 0)
            {
                return value;
            }
            const float old_weight = static_cast<float>(this->frames_left) / static_cast<float>(GAIN_RAMP_FRAMES);
            const float mixed = line.Read(this->previous) * old_weight + value * (1.0f - old_weight);
            --this->frames_left;
            this->StartPending();
            return mixed;
        }

        [[nodiscard]] bool IsMoving() const noexcept
        {
            return this->frames_left != 0;
        }

        // 今、読んでいる遅れのうち、長いほう。
        [[nodiscard]] uint32_t GetLongestDelay() const noexcept
        {
            return this->frames_left != 0 ? std::max(this->current, this->previous) : this->current;
        }

      private:
        void StartPending() noexcept
        {
            if (this->frames_left != 0 || this->pending == this->current)
            {
                return;
            }
            this->previous = this->current;
            this->current = this->pending;
            this->frames_left = GAIN_RAMP_FRAMES;
        }

        uint32_t current = 1;
        uint32_t previous = 1;
        uint32_t pending = 1;
        uint32_t frames_left = 0;
    };
}

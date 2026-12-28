#include "pch.h"
#include "Audio/AudioDevice.h"

#include "Audio/AudioVoice.h"

#include <miniaudio.h>
#include <objbase.h>

namespace SDEngine::Audio
{
    namespace
    {
        // 装置に 1 回で渡す長さ（10 ms）。低遅延の既定と同じ。
        constexpr uint32_t DEVICE_PERIOD_FRAMES = 480;

        // ライブラリの確保も、エンジンの確保の数に入れる。
        void* AllocateForDevice(size_t size, void* /*user_data*/)
        {
            return ::operator new(size, std::nothrow);
        }

        void FreeForDevice(void* pointer, void* /*user_data*/)
        {
            ::operator delete(pointer);
        }

        class MiniaudioDevice final : public IAudioDevice
        {
          public:
            MiniaudioDevice() = default;
            MiniaudioDevice(const MiniaudioDevice&) = delete;
            MiniaudioDevice& operator=(const MiniaudioDevice&) = delete;

            ~MiniaudioDevice() override
            {
                this->Close();
            }

            [[nodiscard]] Result<void, std::string> Open(RenderCallback new_callback) override
            {
                this->Close();
                this->callback = std::move(new_callback);

                ma_context_config context_config = ma_context_config_init();
                context_config.allocationCallbacks.onMalloc = &AllocateForDevice;
                context_config.allocationCallbacks.onFree = &FreeForDevice;
                // onRealloc は空のままにする。空だと、ライブラリの確保し直しは失敗する。
                // 確保し直すのは、装置の一覧と、入力の形を変えるときのキャッシュだけ。
                // 再生だけで、形を装置に合わせる今の設定では、どちらも通らない。
                // 装置の一覧やデコードを使うときは、onRealloc を実装する。
                ma_backend backends[] = {ma_backend_wasapi};
                ma_result result = ma_context_init(backends, 1, &context_config, &this->context);
                if (result != MA_SUCCESS)
                {
                    return std::unexpected(std::string(ma_result_description(result)));
                }
                this->has_context = true;

                ma_device_config device_config = ma_device_config_init(ma_device_type_playback);
                device_config.playback.format = ma_format_f32;
                device_config.playback.channels = OUTPUT_CHANNEL_COUNT;
                device_config.sampleRate = OUTPUT_SAMPLE_RATE;
                device_config.periodSizeInFrames = DEVICE_PERIOD_FRAMES;
                // 合計を -1〜1 に切るのは、混ぜる処理が済ませている。
                device_config.noClip = MA_TRUE;
                device_config.dataCallback = &MiniaudioDevice::OnData;
                device_config.pUserData = this;
                result = ma_device_init(&this->context, &device_config, &this->device);
                if (result != MA_SUCCESS)
                {
                    this->Close();
                    return std::unexpected(std::string(ma_result_description(result)));
                }
                this->has_device = true;

                result = ma_device_start(&this->device);
                if (result != MA_SUCCESS)
                {
                    this->Close();
                    return std::unexpected(std::string(ma_result_description(result)));
                }
                // ライブラリは、開いたスレッドに COM の初期化を 1 つ残し、閉じたスレッドで終わらせる。
                // 開くスレッドと閉じるスレッドが違うと、スレッドごとの数が合わない。
                // そのため、開いたスレッドの分をここで戻す。装置が動くあいだは、ライブラリの音のスレッドが COM を保つ。
                if (SUCCEEDED(this->context.win32.CoInitializeResult))
                {
                    CoUninitialize();
                    this->is_com_released = true;
                }
                return {};
            }

            void Close() noexcept override
            {
                if (this->is_com_released)
                {
                    // ライブラリが閉じるときに終わらせる分を、閉じるスレッドで初期化し直す。
                    // 音のスレッドが終わる前に行う。あとだと、COM を保つスレッドが無い時間ができる。
                    // 結果をライブラリに渡すので、初期化できなかったスレッドでは、ライブラリは終わらせない。
                    this->context.win32.CoInitializeResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                    this->is_com_released = false;
                }
                if (this->has_device)
                {
                    // 音のスレッドの終わりを待つ。戻ったあとは、callback が呼ばれない。
                    ma_device_uninit(&this->device);
                    this->has_device = false;
                }
                if (this->has_context)
                {
                    ma_context_uninit(&this->context);
                    this->has_context = false;
                }
                this->callback = nullptr;
            }

          private:
            static void OnData(ma_device* device, void* output, const void* /*input*/, ma_uint32 frame_count)
            {
                MiniaudioDevice* const self = static_cast<MiniaudioDevice*>(device->pUserData);
                self->callback(std::span<float>(static_cast<float*>(output),
                                                static_cast<uint64_t>(frame_count) * OUTPUT_CHANNEL_COUNT));
            }

            ma_context context{};
            ma_device device{};
            bool has_context = false;
            bool has_device = false;
            bool is_com_released = false;
            RenderCallback callback;
        };
    }

    std::unique_ptr<IAudioDevice> CreateDefaultAudioDevice()
    {
        return std::make_unique<MiniaudioDevice>();
    }
}

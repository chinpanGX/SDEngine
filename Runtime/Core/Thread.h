#pragma once

#include <concepts>
#include <exception>
#include <new>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace SDEngine
{
    namespace Detail
    {
        // 新しいスレッドの最初の処理。終了処理を登録し（MSVC ではスレッドごとに要る）、スレッド名を付ける。
        void PrepareCurrentThread(std::string_view name);

        // スレッドの一番外側で捕まえた例外を、スレッド名と一緒にログに書く。
        void ReportThreadException(std::string_view name, const std::exception_ptr& exception);
    }

    // スレッドはこの関数だけで作る（D-ENG-38）。std::jthread を返すので、破棄すると停止を伝えて終わるのを待つ。
    // function は std::stop_token を受け、停止を伝えられたら戻る。
    template <typename Function>
        requires std::invocable<Function&, std::stop_token>
    [[nodiscard]] std::jthread StartThread(std::string name, Function function)
    {
        return std::jthread(
            [name = std::move(name), function = std::move(function)](std::stop_token stop_token) mutable {
                Detail::PrepareCurrentThread(name);
                try
                {
                    function(std::move(stop_token));
                }
                catch (const std::bad_alloc&)
                {
                    // メモリ不足は回復できないので捕まえない（D-ENG-19）。登録した終了処理がログを書いて終える。
                    throw;
                }
                catch (...)
                {
                    // スレッドの一番外側は、例外を捕まえる境目（D-ENG-24）。握りつぶさずにログに書く。
                    Detail::ReportThreadException(name, std::current_exception());
                }
            });
    }
}

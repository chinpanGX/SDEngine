#pragma once

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Assert.h"
#include "Core/EngineApi.h"
#include "Core/Log.h"
#include "Core/MacroConcat.h"

namespace SDEngine
{
    // 自己登録の 1 件が持つもの。名前（重なりの検査と並べ替えに使う）。
    template <typename Entry>
    concept AutoRegistryEntry = requires(const Entry& entry) {
        { entry.name } -> std::convertible_to<std::string_view>;
    };

    // 種類（Entry）ごとの、自己登録の一覧。登録するファイルが、一覧や switch を変えずに足せる。
    // Add は静的な初期化のとき（単一スレッド）に呼ぶ。翻訳単位をまたぐ初期化の順は決まらないので、
    // GetEntries は登録の順ではなく名前の順に並べて返す。
    template <typename Entry>
        requires AutoRegistryEntry<Entry>
    class AutoRegistry
    {
      public:
        static void Add(Entry entry)
        {
            Storage& storage = GetStorage();
            storage.entries.push_back(std::move(entry));
            storage.checked = false;
        }

        // 名前の順。最初に呼ばれたとき（登録のあとで足されたときは次に呼ばれたとき）に、名前の重なりを調べる。
        // 重なっていたら、重なった名前をログに書いて Check で止める（プログラムの誤り）。
        [[nodiscard]] static std::span<const Entry> GetEntries()
        {
            Storage& storage = GetStorage();
            if (!storage.checked)
            {
                SortAndCheck(storage.entries);
                storage.checked = true;
            }
            return storage.entries;
        }

      private:
        struct Storage
        {
            std::vector<Entry> entries;
            bool checked = false;
        };

        // 関数の中の static にして、静的な初期化の順に左右されないようにする。
        static Storage& GetStorage()
        {
            static Storage storage;
            return storage;
        }

        static void SortAndCheck(std::vector<Entry>& entries)
        {
            std::ranges::stable_sort(entries, {}, [](const Entry& entry) { return std::string_view(entry.name); });
            bool duplicated = false;
            for (uint32_t i = 1; i < static_cast<uint32_t>(entries.size()); ++i)
            {
                const std::string_view previous = entries[i - 1].name;
                if (previous == std::string_view(entries[i].name))
                {
                    LogError("自己登録の名前が重なっている: " + std::string(previous));
                    duplicated = true;
                }
            }
            Check(!duplicated, "自己登録の名前が重なっている");
        }
    };
}

// 自己登録の 1 件を足す。.cpp のファイルの先頭の階層（無名の名前空間の中でもよい）に、Id ごとに 1 回書く。
//   SDENGINE_AUTO_REGISTER(Entry, MyEntry, {.name = "MyEntry"});
// Id
// は、その翻訳単位の中で重ならない識別子。静的な初期化で確保する（起動のときだけなので、定常状態の確保の禁止の対象外）。
// 静的ライブラリの中の登録は、リンクで消えないよう /WHOLEARCHIVE で残す。
#define SDENGINE_AUTO_REGISTER(Entry, Id, ...)                                                                         \
    [[maybe_unused]] const bool SDENGINE_DETAIL_CONCAT(sd_auto_registration_, Id) =                                    \
        (::SDEngine::AutoRegistry<Entry>::Add(Entry __VA_ARGS__), true)

#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "Core/Guid.h"

namespace SDEngine::Scene
{
    class Scene;
}

namespace SDEngine::EditorLink
{
    // 故障の注入（`--fault corrupt=<guid>:<field>`。テストのための引数。21_通信と同期 3.4 節の digest の確認用）。
    // 指定したエンティティのフィールドの値を、1 度だけ変える。ずれを見つけたエディタが全体送り直しをしたあとに、
    // もう一度壊すと復旧を確かめられないので、1 度で終わる。
    class FaultInjector
    {
      public:
        // 「<guid>:<field>」の形。guid は 32 桁、field は型情報の名前。ほかの形は nullopt。
        [[nodiscard]] static std::optional<FaultInjector> ParseCorrupt(std::string_view value);

        // エンティティがいて、フィールドを変えられたら、変えて true を返し、以後は何もしない。
        // 数は 1 足し、配列は先頭の要素に 1 足し、真偽は反転し、文字列は後ろに x を足す。
        bool Apply(Scene::Scene& scene);

        [[nodiscard]] bool IsDone() const noexcept
        {
            return this->done;
        }

      private:
        FaultInjector(Guid target_guid, std::string target_field);

        Guid guid;
        std::string field;
        bool done = false;
    };
}

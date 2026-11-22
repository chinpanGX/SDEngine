#pragma once

#include <exception>

namespace SDEngine
{
    // キャンセルされた処理が投げる例外（FR-TASK-04 でも使う）。
    // std::exception を継承し、what() は固定の文を返す。DescribeException() が型の名前と what() をログに書けるようにするため（D-ENG-55）。
    class OperationCanceledException : public std::exception
    {
      public:
        [[nodiscard]] const char* what() const noexcept override
        {
            return "operation canceled";
        }
    };
}

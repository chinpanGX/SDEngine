#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "Core/Result.h"

namespace SDEngine::Scene
{
    // Unity の PlayerPrefs に当たる、スクリプトの入口。メインスレッドだけで使う。
    // Set で入れた値は、まずメモリーに置く。ファイルには、Save を呼んだとき、再生を止めたとき、
    // ゲームを閉じるときに書く。異常終了では、最後に書いたあとの値を失う。
    // 名前は大文字と小文字を区別する。名前と文字列は、途中に \0 があれば、その前までを使う。
    class PlayerPrefs
    {
      public:
        static void SetInt(std::string_view name, int32_t value);
        static void SetFloat(std::string_view name, float value);
        static void SetString(std::string_view name, std::string_view value);

        // 名前が無いか、種類が違えば default_value。
        [[nodiscard]] static int32_t GetInt(std::string_view name, int32_t default_value = 0);
        [[nodiscard]] static float GetFloat(std::string_view name, float default_value = 0.0f);
        [[nodiscard]] static std::string GetString(std::string_view name, std::string_view default_value = {});

        [[nodiscard]] static bool HasKey(std::string_view name);
        static void DeleteKey(std::string_view name);
        static void DeleteAll();

        // 失敗の理由（日本語）を返す。ログにもエラーを出す。前に書いた中身は残る。
        static Result<void, std::string> Save();
    };

    // ここから下はエンジンが使う。スクリプトからは呼ばない。

    // 書いてから、メモリーの値を捨てる。次に使うとき、その時の保存のフォルダから読み直す。
    // 書けなければ、まだ書いていない変更だけを残し、次に読んだ値に重ねる。
    void ReleasePlayerPrefs();

    // メモリーの値を書かずに捨て、PlayerPrefs.json を消す。
    // 消すのは、値を読んだファイルと、今の保存のフォルダのファイル。無ければ何もしない。
    // 消せなければ、エラーをログに出す。
    void ClearAllPlayerPrefs();
}

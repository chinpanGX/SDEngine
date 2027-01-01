#pragma once

#include <filesystem>
#include <optional>
#include <string_view>

namespace SDEngine::Scene
{
    // Unity の Application に当たる、スクリプトの入口。
    class Application
    {
      public:
        // 保存のフォルダ。初めて呼んだときにフォルダを作る。作れなければエラーをログに 1 回出し、パスは返す。
        // 会社名か製品名がフォルダにできない名前なら、エラーをログに 1 回出し、空のパスを返す。
        // メインスレッドだけで使う。
        [[nodiscard]] static std::filesystem::path GetPersistentDataPath();
    };

    // ここから下はエンジンが使う。スクリプトからは呼ばない。

    // 次の 2 つは、呼ぶたびに「初めて」と「ログは 1 回」を数え直す。フォルダは作らない。
    // 空を渡すと、一時のフォルダに戻す。
    void SetPersistentDataPath(std::filesystem::path path);
    // フォルダにできない名前のとき。GetPersistentDataPath は空を返し、一時のフォルダも作らない。
    void DisablePersistentDataPath();
    // root の下の <会社名>/<製品名>。使えない文字は _ に替える。フォルダにできない名前なら nullopt。
    [[nodiscard]] std::optional<std::filesystem::path> MakePersistentDataPath(const std::filesystem::path& root,
                                                                              std::string_view company_name,
                                                                              std::string_view product_name);
    // Windows がファイルとフォルダの名前に使わせない名前（CON など）。大文字と小文字を区別しない。拡張子は見ない。
    [[nodiscard]] bool IsReservedName(std::string_view name);
    // 一時のフォルダを作っていれば消す。SetPersistentDataPath で決めたフォルダは消さない。
    // 消せなければ、警告をログに出してフォルダを残す。例外は投げない。次に呼ばれたら、また消す。
    void RemoveTemporaryDataPath();
}

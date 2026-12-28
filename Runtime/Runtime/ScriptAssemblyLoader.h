#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace SDEngine
{
    // LoadScriptAssemblies が読む、プロジェクトの Library/ の下のフォルダの名前。
    inline constexpr std::string_view SCRIPT_ASSEMBLIES_FOLDER = "ScriptAssemblies";
    inline constexpr std::string_view TEST_ASSEMBLIES_FOLDER = "TestAssemblies";

    // プロジェクトの Library/ の下の folder_name のフォルダの DLL を、すべて読む。
    // テスト用の DLL を読むときは、SCRIPT_ASSEMBLIES_FOLDER を先に読む。
    // テスト用の DLL が参照するゲームの DLL を、OS がすでに読んだものから解決するため。
    // 読むのは、プロセスごとの一時フォルダに写した DLL。
    // 元の DLL を、動いている間も次のビルドで上書きできるようにするため。
    // DLL は、読んだときの初期化で、コンポーネントとシステムを自分で登録する。
    // そのため、システムの順番を作る前に呼ぶ。
    // 読めない DLL は、名前と理由をエラーのログに 1 行出して飛ばす。フォルダが無いときは、何もしない。
    // 今のエンジンの版の印を持たない DLL（ヘッダが変わる前に作ったもの、構成が違うもの）も、読まずに飛ばす。
    // 読むと、DLL の初期化の中で落ちることがあるため。スクリプトを作り直すと、印が付く。
    // 読んだ DLL は外さない。登録した型が、DLL の中のコードを指し続けるため。
    // 戻り値は、読めた DLL のファイル名。
    std::vector<std::string> LoadScriptAssemblies(const std::filesystem::path& project_directory,
                                                  std::string_view folder_name = SCRIPT_ASSEMBLIES_FOLDER);

    // Library/ の下の folder_name のフォルダの DLL を、すべて読めたら true。DLL が 0 個のときも true。
    // 読めた DLL だけで進むと、型やテストが抜けた理由が分からなくなる実行の種類が、これで止める。
    [[nodiscard]] bool LoadAllScriptAssemblies(const std::filesystem::path& project_directory,
                                               std::string_view folder_name);
}

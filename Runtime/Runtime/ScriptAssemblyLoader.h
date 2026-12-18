#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace SDEngine
{
    // プロジェクトの Library/ScriptAssemblies/ のスクリプトの DLL を、すべて読む。
    // 読むのは、プロセスごとの一時フォルダに写した DLL。
    // 元の DLL を、動いている間も次のビルドで上書きできるようにするため。
    // DLL は、読んだときの初期化で、コンポーネントとシステムを自分で登録する。
    // そのため、システムの順番を作る前に呼ぶ。
    // 読めない DLL は、名前と理由をエラーのログに 1 行出して飛ばす。フォルダが無いときは、何もしない。
    // 読んだ DLL は外さない。登録した型が、DLL の中のコードを指し続けるため。
    // 戻り値は、読めた DLL のファイル名。
    std::vector<std::string> LoadScriptAssemblies(const std::filesystem::path& project_directory);
}

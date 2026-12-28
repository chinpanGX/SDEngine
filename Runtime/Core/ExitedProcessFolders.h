#pragma once

#include <filesystem>

namespace SDEngine
{
    // root の直下の、名前がプロセス ID だけのフォルダのうち、その ID のプロセスが無いものを消す。
    // ほかの名前と、動いているプロセスのフォルダは消さない。消せないものは、ログを出さずに飛ばす。
    void RemoveFoldersOfExitedProcesses(const std::filesystem::path& root);
}

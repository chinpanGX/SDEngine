// テストのマクロは、テスト用のアセンブリだけで使える。このファイルだけをテスト用にする。
// プロジェクトの定義に足すと、ほかの .cpp もテスト用になるため。
#define SDENGINE_TEST_ASSEMBLY
#include "Scene/ScriptTest.h"

// 実行の順が、書いた順でなく名前の順になることを、テストの exe が確かめる。
SDENGINE_TEST(Order_B)
{
}

SDENGINE_TEST(Order_A)
{
}

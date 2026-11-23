#pragma once

// マクロの引数を展開してから連結する（登録マクロの変数名を作るのに使う）。
#define SDENGINE_DETAIL_CONCAT_INNER(a, b) a##b
#define SDENGINE_DETAIL_CONCAT(a, b) SDENGINE_DETAIL_CONCAT_INNER(a, b)

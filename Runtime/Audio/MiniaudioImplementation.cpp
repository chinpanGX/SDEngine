// 単一ヘッダのライブラリの実体を置く、ただ 1 つの .cpp。
// OGG を読む部品は、宣言だけを先に見せる。miniaudio は、これを見て OGG を読めるようにする。実体は stb_vorbis.c に置く。
#define STB_VORBIS_HEADER_ONLY
#include <extras/stb_vorbis.c>

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

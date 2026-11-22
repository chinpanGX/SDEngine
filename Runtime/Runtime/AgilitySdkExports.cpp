// Agility SDK を使うことを、D3D12 のローダに知らせる書き出し（D-ENG-02）。
// ローダは exe の書き出しだけを見るので、RenderHardwareInterface（静的ライブラリ）ではなく exe に置く。
// 版は Agility SDK のヘッダの D3D12_SDK_VERSION（620）と同じ値。d3d12.h を RenderHardwareInterface
// の外で読まないため、数字で書く。
#include <windows.h>

extern "C"
{
    __declspec(dllexport) extern const UINT D3D12SDKVersion = 620;
    __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}

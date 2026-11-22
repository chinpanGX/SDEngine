// テストの exe も、Runtime.exe と同じく Agility SDK 1.620 を exe の隣の D3D12 から読む（D-ENG-02）。
// ローダは exe の書き出しだけを見るので、テストの exe にも置く。
#include <windows.h>

#include <d3d12.h>

static_assert(D3D12_SDK_VERSION == 620, "Agility SDK のヘッダの版が D-ENG-02 の 620 と違う");

extern "C"
{
    __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
    __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}

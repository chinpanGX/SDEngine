#pragma once

// RenderHardwareInterface のプリコンパイルヘッダ。重くて変わらないヘッダだけを集める（D-ENG-35）。
// このライブラリが使い始めた外部ライブラリのヘッダは、ここに足す。
#include "Core/StandardHeaders.h"

// Agility SDK のヘッダ（Cpp.Packages.props が Windows SDK より先に探す）。RenderHardwareInterface
// の外の公開ヘッダには出さない。
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

// PIX のマーカー（D-ENG-35）。USE_PIX を先に定義し、Release でもマーカーを出す（PIX が無ければ何も起きない）。
#ifndef USE_PIX
#define USE_PIX
#endif
#include <pix3.h>

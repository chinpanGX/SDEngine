#pragma once

// Asset のプリコンパイルヘッダ。重くて変わらないヘッダだけを集める（D-ENG-35）。
// このライブラリが使い始めた外部ライブラリのヘッダは、ここに足す。
#include "Core/StandardHeaders.h"

#include <nlohmann/json.hpp>
#include <ryml.hpp>

#include <wincodec.h>
#include <DirectXTex.h>

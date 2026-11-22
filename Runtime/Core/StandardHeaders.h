#pragma once

// 各ライブラリの pch.h が読む、重くて変わらないヘッダ（D-ENG-35）。
// import std; は使わない（外部ライブラリが中で STL を読むので速くならず、#include との順番でエラーになる）。
// 自分のヘッダはよく変わるので、ここにも pch.h にも入れない。外部ライブラリは、使うライブラリの pch.h に足す。

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <concepts>
#include <condition_variable>
#include <coroutine>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <source_location>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

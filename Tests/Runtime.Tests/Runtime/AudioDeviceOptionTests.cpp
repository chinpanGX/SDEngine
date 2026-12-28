#include <doctest/doctest.h>

#include "Runtime/CommandLine.h"

using SDEngine::CommandLineOptions;
using SDEngine::ShouldOpenAudioDevice;

// --null-render は --editor が無いと解析でエラーになるので、解析を通さずに値を作る。
TEST_CASE("audio device option: automated runs stay silent")
{
    CHECK(ShouldOpenAudioDevice(CommandLineOptions{}));

    CommandLineOptions null_render;
    null_render.null_render = true;
    CHECK_FALSE(ShouldOpenAudioDevice(null_render));

    CommandLineOptions capture_lockstep;
    capture_lockstep.capture_lockstep = true;
    CHECK_FALSE(ShouldOpenAudioDevice(capture_lockstep));

    CommandLineOptions test_mode;
    test_mode.test_mode = true;
    CHECK_FALSE(ShouldOpenAudioDevice(test_mode));
}

// 環境光の LUT の大きさ（FR-RND-05。C++ の EnvironmentSizes と HLSL の EnvironmentIbl.hlsli が共にこれを読む 1 か所）。
// マクロだけで書く（C++ と HLSL の両方で読めるように）。計画 決めたこと 6: キャプチャ 128 x 128、プリフィルタ mip 8 段、DFG 128 x 128。
#ifndef ENVIRONMENT_SETTINGS_HLSLI
#define ENVIRONMENT_SETTINGS_HLSLI

#define ENV_CUBE_SIZE 128u
#define ENV_PREFILTER_MIPS 8u
#define DFG_SIZE 128u

#endif

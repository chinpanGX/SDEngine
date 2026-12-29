using System.Numerics;
using SDEngine.Editor.Core.Inspector;
using Xunit;

namespace SDEngine.Editor.Tests;

// アンカーの 16 個のプリセットが、Unity と同じ値と並びであること。
public class AnchorPresetsTests
{
    // 並びの番号、Key、Name、anchorMin の x y、anchorMax の x y。
    public static readonly TheoryData<int, string, string, float, float, float, float> Table = new()
    {
        { 0, "TopLeft", "Top Left", 0f, 1f, 0f, 1f },
        { 1, "TopCenter", "Top Center", 0.5f, 1f, 0.5f, 1f },
        { 2, "TopRight", "Top Right", 1f, 1f, 1f, 1f },
        { 3, "TopStretch", "Top Stretch", 0f, 1f, 1f, 1f },
        { 4, "MiddleLeft", "Middle Left", 0f, 0.5f, 0f, 0.5f },
        { 5, "MiddleCenter", "Middle Center", 0.5f, 0.5f, 0.5f, 0.5f },
        { 6, "MiddleRight", "Middle Right", 1f, 0.5f, 1f, 0.5f },
        { 7, "MiddleStretch", "Middle Stretch", 0f, 0.5f, 1f, 0.5f },
        { 8, "BottomLeft", "Bottom Left", 0f, 0f, 0f, 0f },
        { 9, "BottomCenter", "Bottom Center", 0.5f, 0f, 0.5f, 0f },
        { 10, "BottomRight", "Bottom Right", 1f, 0f, 1f, 0f },
        { 11, "BottomStretch", "Bottom Stretch", 0f, 0f, 1f, 0f },
        { 12, "StretchLeft", "Stretch Left", 0f, 0f, 0f, 1f },
        { 13, "StretchCenter", "Stretch Center", 0.5f, 0f, 0.5f, 1f },
        { 14, "StretchRight", "Stretch Right", 1f, 0f, 1f, 1f },
        { 15, "StretchStretch", "Stretch Stretch", 0f, 0f, 1f, 1f },
    };

    [Theory]
    [MemberData(nameof(Table))]
    public void PresetsMatchUnity(int index, string key, string name, float minX, float minY, float maxX, float maxY)
    {
        Assert.Equal(16, AnchorPresets.All.Count);
        Assert.Equal(16, AnchorPresets.All.Select(preset => preset.Key).Distinct().Count());
        var preset = AnchorPresets.All[index];
        Assert.Equal(key, preset.Key);
        Assert.Equal(name, preset.Name);
        Assert.Equal(new Vector2(minX, minY), preset.Min);
        Assert.Equal(new Vector2(maxX, maxY), preset.Max);
        Assert.Same(preset, AnchorPresets.Find(preset.Min, preset.Max));
    }

    // 横と縦の名前は、Name（縦、横の順）の 2 語と同じ。図の一覧の見出しに合わせて、小文字にする。
    [Fact]
    public void HorizontalAndVerticalNamesFollowTheName()
    {
        Assert.All(AnchorPresets.All, preset => Assert.Equal(preset.Name.ToLowerInvariant(), $"{preset.Vertical} {preset.Horizontal}"));
        Assert.Equal(("stretch", "top"), (AnchorPresets.All[3].Horizontal, AnchorPresets.All[3].Vertical));
    }

    [Fact]
    public void FindReturnsNullForOtherAnchors()
    {
        Assert.Null(AnchorPresets.Find(new Vector2(0.25f, 0.5f), new Vector2(0.5f, 0.5f)));
    }
}

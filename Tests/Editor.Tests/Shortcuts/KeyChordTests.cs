using SDEngine.Editor.Core.Shortcuts;
using Xunit;

namespace SDEngine.Editor.Tests.Shortcuts;

public sealed class KeyChordTests
{
    [Theory]
    [InlineData("Q", false, false, false, "Q")]
    [InlineData("Ctrl+Z", true, false, false, "Z")]
    [InlineData("ctrl+shift+alt+f2", true, true, true, "F2")]
    [InlineData("Delete", false, false, false, "Delete")]
    [InlineData("delete", false, false, false, "Delete")]
    [InlineData(" Ctrl + D ", true, false, false, "D")]
    public void ParsesTheChordForm(string text, bool ctrl, bool shift, bool alt, string key)
    {
        Assert.True(KeyChord.TryParse(text, out var chord));
        Assert.Equal(new KeyChord(ctrl, shift, alt, key), chord);
    }

    [Theory]
    [InlineData("")]
    [InlineData("  ")]
    [InlineData("Ctrl+")]
    [InlineData("Ctrl")]
    [InlineData("A+B")]
    [InlineData("+Z")]
    [InlineData(null)]
    public void RejectsMalformedChords(string? text)
    {
        Assert.False(KeyChord.TryParse(text, out _));
        if (text is not null)
        {
            Assert.Throws<FormatException>(() => KeyChord.Parse(text));
        }
    }

    [Theory]
    [InlineData("Ctrl+Z")]
    [InlineData("Q")]
    [InlineData("F2")]
    [InlineData("Delete")]
    [InlineData("Ctrl+Shift+Alt+S")]
    public void ToStringRoundTrips(string text)
    {
        Assert.Equal(text, KeyChord.Parse(text).ToString());
    }

    [Fact]
    public void OnlyModifiedChordsAreSafeInsideATextBox()
    {
        Assert.True(KeyChord.Parse("Ctrl+Z").HasCommandModifier);
        Assert.False(KeyChord.Parse("Q").HasCommandModifier);
        Assert.False(KeyChord.Parse("Delete").HasCommandModifier);
    }
}

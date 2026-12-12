using System.Numerics;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Mathematics;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>数値の欄の書式は、負の 0 を「-0」でなく「0」と書く。</summary>
public sealed class NegativeZeroFormatTests
{
    [Fact]
    public void IdentityRotationEulerFormatsAsZero()
    {
        var euler = EulerAngles.FromQuaternion(Quaternion.Identity);
        Assert.Equal("0", NumberText.Format(euler.X));
        Assert.Equal("0", NumberText.Format(euler.Y));
        Assert.Equal("0", NumberText.Format(euler.Z));
    }

    [Fact]
    public void NegativeZeroFormatsAsZero() => Assert.Equal("0", NumberText.Format(-0.0f));

    [Fact]
    public void OtherValuesKeepSixSignificantDigits() => Assert.Equal("-1.23457", NumberText.Format(-1.2345678f, System.Globalization.CultureInfo.InvariantCulture));
}

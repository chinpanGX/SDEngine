using System.Globalization;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>色の変化の欄（点を足す、動かす、消す、色を変える、混ぜ方、帯の色）。Color over Lifetime の maxGradient で確かめる。</summary>
public sealed class GradientEditorTests
{
    private const string Field = "colorOverLifetime";
    private const double Width = 210;

    private static ParticleFixture Make(GradientData gradient)
    {
        return new ParticleFixture(data => ParticleFixture.Set(data, Field, ("minMaxState", "Gradient"), ("maxGradient", gradient.ToJson())));
    }

    private static GradientData White(params double[] times)
    {
        return new GradientData([.. times.Select(time => new GradientColorKey(time, 1, 1, 1))], [.. times.Select(time => new GradientAlphaKey(time, 1))]);
    }

    private static readonly GradientData BlackToWhite = new([new(0, 0, 0, 0), new(1, 1, 1, 1)], [new(0, 1), new(1, 1)]);

    private static GradientEditorViewModel Row(ParticleFixture rig) => rig.Color(Field).Row<GradientEditorViewModel>("maxGradient");

    private static GradientData Stored(ParticleFixture rig) => GradientData.FromJson(rig.Data.Get(Field)!["maxGradient"]);

    // 操作 1 つが、Undo 1 回で戻る。確かめたあと、やり直しておく。
    private static void AssertOneUndo(ParticleFixture rig, Action edit)
    {
        var before = rig.Json(Field);
        edit();
        var after = rig.Json(Field);
        Assert.NotEqual(before, after);
        rig.Undo.Undo();
        Assert.Equal(before, rig.Json(Field));
        rig.Undo.Redo();
        Assert.Equal(after, rig.Json(Field));
    }

    private static void Drag(GradientEditorViewModel row, double from, double y, params double[] to)
    {
        row.Press(GradientEditorViewModel.PositionOf(from, Width), y, Width);
        foreach (var time in to)
        {
            row.DragTo(GradientEditorViewModel.TimeAt(GradientEditorViewModel.PositionOf(time, Width), Width));
        }
        row.EndDrag();
    }

    private static void Enter(GradientEditorViewModel row, string label, float value) => row.Fields.Single(field => field.Label == label).Value = value;

    [Theory]
    [InlineData(false, 23, 33)] // 帯の下半分、色の点の列
    [InlineData(true, 14, 5)]   // 帯の上半分、不透明度の点の列
    public void Keys_CanBeAddedMovedChangedAndRemoved(bool isAlpha, double bandY, double keyY)
    {
        using var rig = Make(White(0, 1));
        var row = Row(rig);
        double[] Times() => isAlpha ? [.. Stored(rig).AlphaKeys.Select(key => key.Time)] : [.. Stored(rig).ColorKeys.Select(key => key.Time)];
        double[] OtherTimes() => isAlpha ? [.. Stored(rig).ColorKeys.Select(key => key.Time)] : [.. Stored(rig).AlphaKeys.Select(key => key.Time)];
        var (half, threeQuarters, late) = (GradientData.SnapTime(0.5), GradientData.SnapTime(0.75), GradientData.SnapTime(0.9));

        AssertOneUndo(rig, () => Drag(row, 0.5, bandY));
        Assert.Equal([0, half, 1], Times());

        AssertOneUndo(rig, () => Drag(row, 0.5, keyY, 0.6, 0.7, 0.75));
        Assert.Equal([0, threeQuarters, 1], Times());

        Drag(row, 0, keyY, 0.4, 0.8, 0.9);
        Assert.Equal([threeQuarters, late, 1], Times());
        // 越えたあとも、選んでいるのは動かした点。
        Assert.Equal(late, row.Selected!.Time);
        Assert.Equal(isAlpha, row.Selected.IsAlpha);

        if (isAlpha)
        {
            Assert.Equal(["Time", "A"], row.Fields.Select(field => field.Label));
            AssertOneUndo(rig, () => Enter(row, "A", 0.5f));
            Assert.Equal([1, 0.5, 1], Stored(rig).AlphaKeys.Select(key => key.Alpha));
        }
        else
        {
            Assert.Equal(["Time", "R", "G", "B"], row.Fields.Select(field => field.Label));
            AssertOneUndo(rig, () => Enter(row, "R", 0.25f));
            AssertOneUndo(rig, () => Enter(row, "G", 0.5f));
            AssertOneUndo(rig, () => Enter(row, "B", 0.75f));
            Assert.Equal([new(threeQuarters, 1, 1, 1), new(late, 0.25, 0.5, 0.75), new(1, 1, 1, 1)], Stored(rig).ColorKeys);
        }

        AssertOneUndo(rig, row.RemoveSelected);
        Assert.Equal([threeQuarters, 1], Times());
        Assert.Equal([0, 1], OtherTimes());
    }

    [Theory]
    [InlineData(false, 23)]
    [InlineData(true, 14)]
    public void AKeyAddedOnTheBand_FollowsTheDrag_AsOneUndo(bool isAlpha, double bandY)
    {
        using var rig = Make(White(0, 1));
        var row = Row(rig);
        double[] Times() => isAlpha ? [.. Stored(rig).AlphaKeys.Select(key => key.Time)] : [.. Stored(rig).ColorKeys.Select(key => key.Time)];

        // 足して動かすまでが、Undo 1 回。
        AssertOneUndo(rig, () => Drag(row, 0.5, bandY, 0.6, 0.7));
        Assert.Equal([0, GradientData.SnapTime(0.7), 1], Times());
        Assert.Equal(GradientData.SnapTime(0.7), row.Selected!.Time);
        Assert.Equal(isAlpha, row.Selected.IsAlpha);

        // ほかの点を越えても、動くのは足した点。
        AssertOneUndo(rig, () => Drag(row, 0.3, bandY, 0.8, 0.9));
        Assert.Equal([0, GradientData.SnapTime(0.7), GradientData.SnapTime(0.9), 1], Times());

        // 押してすぐ離したときも、Undo 1 回で消える。
        AssertOneUndo(rig, () => Drag(row, 0.2, bandY));
        Assert.Equal(5, Times().Length);

        // 取りやめると、足した点も残らない。
        var before = rig.Json(Field);
        row.Press(GradientEditorViewModel.PositionOf(0.4, Width), bandY, Width);
        row.DragTo(0.45);
        row.CancelDrag();
        Assert.Equal(before, rig.Json(Field));
        Assert.Null(row.Selected);
    }

    [Theory]
    [InlineData(false, 23)]
    [InlineData(true, 14)]
    public void PressingTheBand_WithEightKeys_DoesNothing(bool isAlpha, double bandY)
    {
        using var rig = Make(White([.. Enumerable.Range(0, 8).Select(index => GradientData.SnapTime(index / 7.0))]));
        var row = Row(rig);
        var before = rig.Json(Field);

        Drag(row, 0.5, bandY, 0.6);

        Assert.Equal(before, rig.Json(Field));
        Assert.Equal(8, (isAlpha ? row.AlphaKeys : row.ColorKeys).Count);
        Assert.Null(row.Selected);
        Assert.False(rig.Undo.CanUndo);
    }

    [Fact]
    public void CrossingAKey_IsOneUndo_AndCancelRestoresTheStart()
    {
        using var rig = Make(White(0, 0.5, 1));
        var row = Row(rig);
        AssertOneUndo(rig, () => Drag(row, 0, 33, 0.3, 0.6, 0.9));

        var before = rig.Json(Field);
        row.BeginDrag(row.ColorKeys[0]);
        row.DragTo(0.99);
        row.CancelDrag();
        Assert.Equal(before, rig.Json(Field));
        Assert.Same(row.ColorKeys[0], row.Selected);
    }

    [Fact]
    public void AnAddedKey_HasTheColorAtItsTime()
    {
        using var rig = Make(BlackToWhite);
        var time = GradientData.SnapTime(0.5);

        Assert.NotNull(Row(rig).AddKey(false, 0.5));

        var added = Stored(rig).ColorKeys[1];
        var (r, g, b, _) = BlackToWhite.Evaluate(time);
        Assert.Equal(((float)r, (float)g, (float)b), ((float)added.R, (float)added.G, (float)added.B));
        Assert.InRange(added.R, 0.2, 0.23);
    }

    [Fact]
    public void BandColors_AreSrgbWithTheAlpha_AndFollowTheEdit()
    {
        using var rig = Make(BlackToWhite with { AlphaKeys = [new(0, 1), new(1, 0)] });
        var row = Row(rig);
        Assert.Equal(65, row.BandColors.Count);
        Assert.Equal("#FF000000", row.BandColors[0]);
        Assert.Equal("#00FFFFFF", row.BandColors[64]);
        Assert.All(Bytes(row.BandColors[32]), value => Assert.InRange(value, 126, 128));

        var notified = 0;
        row.PropertyChanged += (_, e) => notified += e.PropertyName == nameof(row.BandColors) ? 1 : 0;
        row.ColorKeys[1].Select();
        Enter(row, "R", 0.25f);
        Enter(row, "G", 0.5f);
        Enter(row, "B", 0.75f);

        Assert.Equal(3, notified);
        var last = Bytes(row.BandColors[64]);
        Assert.InRange(last[1], 136, 138);
        Assert.InRange(last[2], 187, 189);
        Assert.InRange(last[3], 224, 226);
        Assert.Equal("#FF" + row.BandColors[64][3..], row.ColorKeys[1].Fill);
        Assert.Equal("#FF000000", row.AlphaKeys[1].Fill);
        Assert.Equal("#FFFFFFFF", row.AlphaKeys[0].Fill);
    }

    [Fact]
    public void Mode_ChangesTheBand_AndIsSaved()
    {
        using var rig = Make(BlackToWhite);
        var row = Row(rig);
        var keys = Stored(rig).ColorKeys;
        var notified = 0;
        row.PropertyChanged += (_, e) => notified += e.PropertyName == nameof(row.BandColors) ? 1 : 0;

        AssertOneUndo(rig, () => row.Mode = GradientMode.Fixed);

        Assert.True(notified > 0);
        Assert.Equal(keys, Stored(rig).ColorKeys);
        var expected = BlackToWhite with { Mode = GradientMode.Fixed };
        for (var index = 0; index <= 64; index++)
        {
            var value = (int)(expected.Evaluate(index / 64.0).R * 255);
            Assert.Contains(value, new[] { 0, 255 });
            Assert.Equal([value, value, value], Bytes(row.BandColors[index]).Skip(1));
        }
        Assert.Equal(GradientMode.Fixed, GradientData.FromJson(rig.Reload().Get(Field)!["maxGradient"]).Mode);

        rig.Undo.Undo();
        Assert.Equal(GradientMode.Blend, row.Mode);
        Assert.InRange(Bytes(row.BandColors[32])[1], 126, 128);
    }

    [Fact]
    public void Times_AreRounded_AndSurviveSaveAndLoad()
    {
        using var rig = Make(White(0, 0.5, 1));
        var row = Row(rig);

        row.AddKey(false, 0.33);
        Assert.Equal((float)(21627 / 65535.0), Stored(rig).ColorKeys[1].Time);
        row.BeginDrag(row.ColorKeys[2]);
        row.DragTo(0.71);
        row.EndDrag();
        Assert.Equal((float)(46530 / 65535.0), Stored(rig).ColorKeys[2].Time);
        row.ColorKeys[1].Select();
        Enter(row, "Time", 0.12f);
        Assert.Equal((float)(7864 / 65535.0), Stored(rig).ColorKeys[1].Time);

        var loaded = GradientData.FromJson(rig.Reload().Get(Field)!["maxGradient"]);
        Assert.Equal(Stored(rig).ColorKeys, loaded.ColorKeys);
    }

    [Fact]
    public void KeysAtTheSameTime_AreNotAdded_ButCanOverlapByMoving()
    {
        var half = GradientData.SnapTime(0.5);
        using var rig = Make(new GradientData([new(0, 1, 0, 0), new(half, 0, 1, 0), new(1, 0, 0, 1)], [new(0, 1), new(1, 1)]));
        var row = Row(rig);

        Assert.Null(row.AddKey(false, 0.5));
        Assert.False(rig.Undo.CanUndo);

        row.BeginDrag(row.ColorKeys[0]);
        // 越えてから戻っても、同じ時間の点の順は、始めの並びの順になる。
        row.DragTo(0.8);
        row.DragTo(0.5);
        row.EndDrag();
        Assert.Equal([new(half, 1, 0, 0), new(half, 0, 1, 0), new(1, 0, 0, 1)], Stored(rig).ColorKeys);
        Assert.Same(row.ColorKeys[0], row.Selected);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void TheNumberOfKeys_StaysBetweenOneAndEight(bool isAlpha)
    {
        using var full = Make(White([.. Enumerable.Range(0, 8).Select(index => GradientData.SnapTime(index / 7.0))]));
        Assert.Null(Row(full).AddKey(isAlpha, 0.5));
        Assert.Equal(8, (isAlpha ? Row(full).AlphaKeys : Row(full).ColorKeys).Count);
        Assert.False(full.Undo.CanUndo);

        using var single = Make(White(0));
        var row = Row(single);
        (isAlpha ? row.AlphaKeys : row.ColorKeys)[0].Select();
        row.RemoveSelected();
        Assert.Single(isAlpha ? row.AlphaKeys : row.ColorKeys);
        Assert.False(single.Undo.CanUndo);
    }

    [Fact]
    public void Numbers_AreClamped_AndNotANumberIsIgnored()
    {
        using var rig = Make(White(0, 1));
        var row = Row(rig);
        row.ColorKeys[1].Select();
        Enter(row, "R", float.NaN);
        Enter(row, "Time", float.NaN);
        Assert.False(rig.Undo.CanUndo);
        Enter(row, "R", -2f);
        Enter(row, "G", 5f);
        Assert.Equal(new GradientColorKey(1, 0, 1, 1), Stored(rig).ColorKeys[1]);
    }

    private static int[] Bytes(string color)
    {
        return [.. Enumerable.Range(0, 4).Select(index => int.Parse(color.AsSpan(1 + (index * 2), 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture))];
    }
}

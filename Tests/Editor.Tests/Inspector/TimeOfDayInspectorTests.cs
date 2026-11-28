using SDEngine.Editor.Core.Inspector.Fields;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-TOD-01 の受け入れ条件 1: Time Of Day の Inspector（型情報から組み立てる。専用の画面は無い）。
public class TimeOfDayInspectorTests
{
    [Fact]
    public void The_inspector_shows_the_four_fields_of_S16_in_order()
    {
        var (_, _, _, component) = InspectorFixture.ComponentOfNew("TimeOfDay");

        Assert.Equal(["Time", "Day Length", "Sun Source", "Orbit Tilt"], component.Rows.Select(row => row.Label));
        var time = Assert.IsType<FloatFieldViewModel>(component.Rows[0]);
        Assert.True(time.IsSlider);
        Assert.Equal(0.0f, time.Minimum);
        Assert.Equal(1.0f, time.Maximum);
        Assert.Equal(0.5f, time.Value);
        var dayLength = Assert.IsType<FloatFieldViewModel>(component.Rows[1]);
        Assert.False(dayLength.IsSlider);
        Assert.Equal("sec", dayLength.Unit);
        Assert.Equal(120.0f, dayLength.Value);
        var sunSource = Assert.IsType<EntityReferenceFieldViewModel>(component.Rows[2]);
        Assert.Null(sunSource.Target);
        Assert.Equal(["Light"], sunSource.RequiredComponents);
        var orbitTilt = Assert.IsType<FloatFieldViewModel>(component.Rows[3]);
        Assert.Equal("deg", orbitTilt.Unit);
        Assert.Equal(35.0f, orbitTilt.Value);
        Assert.Equal(89.0f, orbitTilt.Maximum);
    }

    [Fact]
    public void Time_can_be_changed_with_one_undo_step_and_one_change_notification()
    {
        // エディタは再生中かどうかでデータの編集を止めない（D-TOD-03）。ランタイムへの送信は、シーンの変更の通知 1 回から作られる。
        var (scene, entity, undo, component) = InspectorFixture.ComponentOfNew("TimeOfDay");
        var notifications = 0;
        scene.Changed += (_, _) => notifications++;

        component.Field<FloatFieldViewModel>("time").Commit(0.25f);

        Assert.Equal(0.25, double.Parse(scene.Find(entity.Id)!.FindComponent("TimeOfDay")!.Get("time")!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture));
        Assert.Equal(1, undo.UndoCount);
        Assert.Equal(1, notifications);
    }

    [Fact]
    public void Day_length_below_the_minimum_becomes_one_second_and_tilt_is_clamped()
    {
        var (_, _, _, component) = InspectorFixture.ComponentOfNew("TimeOfDay");

        component.Field<FloatFieldViewModel>("dayLength").Commit(0.0f);
        component.Field<FloatFieldViewModel>("orbitTilt").Commit(120.0f);

        Assert.Equal(1.0f, component.Field<FloatFieldViewModel>("dayLength").Value);
        Assert.Equal(89.0f, component.Field<FloatFieldViewModel>("orbitTilt").Value);
    }
}

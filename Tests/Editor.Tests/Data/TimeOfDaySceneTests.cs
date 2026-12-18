using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using Xunit;

namespace SDEngine.Editor.Tests;

//保存 → 読み込みの往復が完全一致。C++ の TimeOfDayTests も同じファイルを読む。
public class TimeOfDaySceneTests
{
    private const string Path = "Tests/Scenes/time_of_day_basic.scene";

    [Fact]
    public void The_scene_file_is_what_SceneYaml_writes_for_the_sample()
    {
        var schema = SampleScenes.LoadSchema();

        Assert.Equal(RepoFile.Read(Path), SceneYaml.Write(SampleScenes.TimeOfDayBasic(schema), schema, SampleScenes.TimeOfDayScripts()));
    }

    [Theory]
    [InlineData(false)]   // 既定値
    [InlineData(true)]    // すべての欄を変えた値（time 0.8125、dayLength 37.5、sunSource は Light、orbitTilt 12.25）
    public void TimeOfDay_round_trips_exactly(bool changeAll)
    {
        var schema = SampleScenes.LoadSchema();
        var scene = changeAll
            ? SampleScenes.TimeOfDayBasic(schema)
            : SampleScenes.TimeOfDayWith(schema, ComponentData.CreateDefault(schema, "TimeOfDay"));

        var scripts = SampleScenes.TimeOfDayScripts();
        var yaml = SceneYaml.Write(scene, schema, scripts);
        var reloaded = SceneYaml.Read(yaml, schema, scripts: scripts);
        var again = new SceneDocument();
        again.ReplaceAll(reloaded);

        Assert.Equal(yaml, SceneYaml.Write(again, schema, scripts));
        var before = scene.Find(SampleScenes.ClockId)!.FindComponent("TimeOfDay")!;
        var after = again.Find(SampleScenes.ClockId)!.FindComponent("TimeOfDay")!;
        foreach (var field in new[] { "time", "dayLength", "orbitTilt" })
        {
            Assert.Equal(Number(before, field), Number(after, field));
        }
        Assert.Equal(before.Get("sunSource")?.ToJsonString(), after.Get("sunSource")?.ToJsonString());
    }

    private static double Number(ComponentData component, string field)
    {
        return double.Parse(component.Get(field)!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture);
    }

    [Fact]
    public void The_changed_values_are_read_back()
    {
        var schema = SampleScenes.LoadSchema();

        var entities = SceneYaml.Read(RepoFile.Read(Path), schema, scripts: SampleScenes.TimeOfDayScripts());

        var clock = entities.Single(entity => entity.Id == SampleScenes.ClockId).FindComponent("TimeOfDay")!;
        Assert.Equal(0.8125, clock.Get("time")!.GetValue<double>());
        Assert.Equal(37.5, clock.Get("dayLength")!.GetValue<double>());
        Assert.Equal(SampleScenes.SunId.ToString(), clock.Get("sunSource")!["entity"]!.GetValue<string>());
        Assert.Equal(12.25, clock.Get("orbitTilt")!.GetValue<double>());
    }
}

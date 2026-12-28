using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using Xunit;

namespace SDEngine.Editor.Tests;

// Animator コンポーネントの Inspector。Animator は型情報からの自動表示で出す（手書きの Inspector は要らない）。
// Clips は Unity の配列の見せ方（要素の数、要素ごとのアセット参照の欄、「+」「−」）、Speed は 0 以上、再生位置は出さない。
public sealed class AnimatorInspectorViewModelTests
{
    private static ComponentInspectorViewModel Build()
    {
        return InspectorViewModelBuilder.Build(SchemaFixtures.LightLike, new ComponentData("Animator"));
    }

    [Fact]
    public void Animator_rows_are_Enabled_Clips_CurrentClip_Speed_Loop_and_no_playback_position()
    {
        using var animator = Build();

        Assert.Equal(["enabled", "controller", "clips", "currentClip", "speed", "loop"], animator.Fields.Select(field => field.Name));
        Assert.DoesNotContain(animator.Fields, field => field.Name.Contains("time", StringComparison.OrdinalIgnoreCase)
            || field.Name.Contains("position", StringComparison.OrdinalIgnoreCase));
        Assert.Null(animator.CustomEditor);
    }

    [Fact]
    public void Defaults_are_no_clips_current_clip_0_speed_1_and_loop_on()
    {
        using var animator = Build();

        Assert.Equal(0, animator.Field<AssetReferenceListFieldViewModel>("clips").Count);
        Assert.Equal(0, animator.Field<IntFieldViewModel>("currentClip").Value);
        Assert.Equal(1.0f, animator.Field<FloatFieldViewModel>("speed").Value);
        Assert.True(animator.Field<BoolFieldViewModel>("loop").Value);
    }

    [Fact]
    public void Plus_adds_an_empty_AnimationClip_element_and_minus_removes_it()
    {
        using var animator = Build();
        var clips = animator.Field<AssetReferenceListFieldViewModel>("clips");

        clips.AddCommand.Execute(null);

        Assert.Equal(1, clips.Count);
        Assert.Equal("None (AnimationClip)", clips.Elements.Single().DisplayText);
        clips.RemoveCommand.Execute(null);
        Assert.Equal(0, clips.Count);
        Assert.False(clips.RemoveCommand.CanExecute(null));
    }

    [Fact]
    public void Speed_is_clamped_to_zero_or_more()
    {
        using var animator = Build();
        var speed = animator.Field<FloatFieldViewModel>("speed");

        speed.Commit(-2.0f);

        Assert.Equal(0.0f, speed.Value);
    }
}

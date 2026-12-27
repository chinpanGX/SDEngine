using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests;

// Image の Preserve Aspect の欄の出し分け。リポジトリの schema.json の条件を、そのまま確かめる。
public class ImageInspectorTests
{
    private static (ComponentInspectorViewModel Image, BoolFieldViewModel PreserveAspect) NewImage(bool withSourceImage)
    {
        var (_, _, _, image) = InspectorFixture.ComponentOfNew("Image");
        if (withSourceImage)
        {
            AssignSourceImage(image);
        }
        return (image, image.Field<BoolFieldViewModel>("preserveAspect"));
    }

    private static void AssignSourceImage(ComponentInspectorViewModel image)
    {
        image.Field<AssetReferenceFieldViewModel>("sprite").Assign(new AssetDragData(AssetGuid.NewId(), AssetDragData.MainAssetFileId, "Texture"));
    }

    [Theory]
    [InlineData("Simple", true)]
    [InlineData("Filled", true)]
    [InlineData("Sliced", false)]
    public void Preserve_aspect_is_shown_for_simple_and_filled_with_a_source_image(string type, bool expected)
    {
        var (image, preserveAspect) = NewImage(withSourceImage: true);

        image.Field<EnumFieldViewModel>("type").Commit(type);

        Assert.Equal(expected, preserveAspect.IsVisible);
    }

    [Theory]
    [InlineData("Simple")]
    [InlineData("Filled")]
    [InlineData("Sliced")]
    public void Preserve_aspect_is_hidden_without_a_source_image(string type)
    {
        var (image, preserveAspect) = NewImage(withSourceImage: false);

        image.Field<EnumFieldViewModel>("type").Commit(type);

        Assert.False(preserveAspect.IsVisible);
    }

    [Fact]
    public void Preserve_aspect_follows_the_image_type_and_the_source_image_at_once()
    {
        var (image, preserveAspect) = NewImage(withSourceImage: false);
        var type = image.Field<EnumFieldViewModel>("type");
        var sprite = image.Field<AssetReferenceFieldViewModel>("sprite");

        Assert.False(preserveAspect.IsVisible);
        AssignSourceImage(image);
        Assert.True(preserveAspect.IsVisible);
        type.Commit("Sliced");
        Assert.False(preserveAspect.IsVisible);
        type.Commit("Filled");
        Assert.True(preserveAspect.IsVisible);
        sprite.Assign(null);
        Assert.False(preserveAspect.IsVisible);
    }

    [Fact]
    public void Hiding_preserve_aspect_keeps_the_stored_value()
    {
        var (image, preserveAspect) = NewImage(withSourceImage: true);
        preserveAspect.Commit(true);

        image.Field<EnumFieldViewModel>("type").Commit("Sliced");
        Assert.False(preserveAspect.IsVisible);
        Assert.True(preserveAspect.Value);

        image.Field<AssetReferenceFieldViewModel>("sprite").Assign(null);
        image.Field<EnumFieldViewModel>("type").Commit("Simple");
        Assert.False(preserveAspect.IsVisible);
        Assert.True(preserveAspect.Value);
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// 受け入れ条件 2（FR-INS-06）: Add Override の検索文字による絞り込み、カテゴリごとの分類、追加済みのオーバーライドの無効フラグ。
// 補助: 一覧の出どころは型情報の volumeOverrides だけ（D-VOL-14。components の型は出ない）。
public class AddOverrideViewModelTests
{
    private static (AddOverrideViewModel Popup, VolumeProfileDocument Profile, UndoStack Undo) Create(Core.Schema.SchemaDocument? schema = null)
    {
        schema ??= VolumeFixtures.Schema;
        var profile = new VolumeProfileDocument(schema, path: null);
        var undo = new UndoStack();
        return (new AddOverrideViewModel(profile, undo, schema), profile, undo);
    }

    private static Core.Schema.SchemaDocument SchemaWithCategories(params (string Type, string Category)[] overrides)
    {
        return VolumeFixtures.CreateSchema(array =>
        {
            array.Clear();
            foreach (var (type, category) in overrides)
            {
                array.Add(JsonNode.Parse($$"""
                    {
                      "category": "{{category}}", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "{{type}}",
                      "fields": [ { "default": { "override": false, "value": 1.0 }, "ftype": "float", "meta": {}, "name": "strength" } ]
                    }
                    """));
            }
        });
    }

    [Fact]
    public void The_list_comes_from_volumeOverrides_only_and_never_from_components()
    {
        var (popup, _, _) = Create();

        // schema.json の components には Light、Camera、Volume などがあるが、一覧には出ない。
        Assert.Equal(["TestVolumeAll", "TestVolumeSecond"], popup.AllItems.Select(item => item.TypeName));
        Assert.DoesNotContain(popup.AllItems, item => item.TypeName is "Light" or "Camera" or "Volume" or "Transform");
        Assert.NotEmpty(VolumeFixtures.Schema.Components);
    }

    [Fact]
    public void A_type_that_is_in_components_but_not_in_volumeOverrides_is_not_offered()
    {
        var schema = SchemaWithCategories(("OnlyOverride", "Post-processing"));
        var (popup, _, _) = Create(schema);

        Assert.Equal(["OnlyOverride"], popup.AllItems.Select(item => item.TypeName));
    }

    [Fact]
    public void Search_text_filters_by_display_name_across_categories_ignoring_case()
    {
        var (popup, _, _) = Create();

        popup.SearchText = "second";
        Assert.Equal(["TestVolumeSecond"], popup.VisibleItems.Select(item => item.TypeName));
        Assert.True(popup.IsSearching);
        Assert.False(popup.ShowsCategories);
        Assert.True(popup.ShowsItems);

        popup.SearchText = "VOLUME";
        Assert.Equal(["TestVolumeAll", "TestVolumeSecond"], popup.VisibleItems.Select(item => item.TypeName));

        popup.SearchText = "no such effect";
        Assert.Empty(popup.VisibleItems);

        popup.SearchText = string.Empty;
        Assert.False(popup.IsSearching);
        Assert.True(popup.ShowsCategories);
    }

    [Fact]
    public void Items_are_grouped_by_category_and_the_categories_follow_the_order_of_D_VOL_10()
    {
        var schema = SchemaWithCategories(
            ("Zeta", "Exposure"), ("Alpha", "Sky"), ("Beta", "Lighting"), ("Gamma", "Post-processing"), ("Delta", "Post-processing"));
        var (popup, _, _) = Create(schema);

        Assert.Equal(["Post-processing", "Lighting", "Sky", "Exposure"], popup.Categories.Select(category => category.Name));
        Assert.Equal(["Delta", "Gamma"], popup.Categories[0].Items.Select(item => item.TypeName));
        Assert.Equal(["Beta"], popup.Categories[1].Items.Select(item => item.TypeName));
    }

    [Fact]
    public void The_test_overrides_are_split_into_Post_processing_and_Lighting()
    {
        var (popup, _, _) = Create();

        Assert.Equal(["Post-processing", "Lighting"], popup.Categories.Select(category => category.Name));
        Assert.Equal(["TestVolumeAll"], popup.Categories[0].Items.Select(item => item.TypeName));
        Assert.Equal(["TestVolumeSecond"], popup.Categories[1].Items.Select(item => item.TypeName));
    }

    [Fact]
    public void Opening_a_category_shows_its_items_and_closing_goes_back_to_the_categories()
    {
        var (popup, _, _) = Create();
        Assert.True(popup.ShowsCategories);
        Assert.Empty(popup.VisibleItems);

        popup.OpenCategory = "Lighting";

        Assert.False(popup.ShowsCategories);
        Assert.True(popup.ShowsBack);
        Assert.Equal("< Lighting", popup.BackLabel);
        Assert.Equal(["TestVolumeSecond"], popup.VisibleItems.Select(item => item.TypeName));

        popup.CloseCategory();

        Assert.True(popup.ShowsCategories);
        Assert.Empty(popup.VisibleItems);
    }

    [Fact]
    public void Overrides_already_in_the_profile_are_flagged_added_and_disabled()
    {
        var schema = VolumeFixtures.Schema;
        var profile = VolumeProfileSerializer.Read(VolumeSamples.SampleText, schema);
        var popup = new AddOverrideViewModel(profile, new UndoStack(), schema);

        Assert.All(popup.AllItems, item =>
        {
            Assert.True(item.IsAdded);
            Assert.False(item.IsEnabled);
            Assert.False(popup.AddCommand.CanExecute(item));
        });
    }

    [Fact]
    public void Adding_an_override_adds_it_with_the_schema_defaults_flags_it_and_is_one_undo_step()
    {
        var (popup, profile, undo) = Create();
        var item = popup.AllItems.Single(candidate => candidate.TypeName == "TestVolumeAll");
        Assert.False(item.IsAdded);
        Assert.True(popup.AddCommand.CanExecute(item));

        popup.AddCommand.Execute(item);

        Assert.Equal(["TestVolumeAll"], profile.Components.Select(component => component.TypeName));
        Assert.True(item.IsAdded);
        Assert.False(item.IsEnabled);
        Assert.False(popup.AddCommand.CanExecute(item));
        Assert.Equal(1, undo.UndoCount);
        Assert.True(profile.IsDirty);
        Assert.Equal(1.0, profile.Find("TestVolumeAll")!.Parameters["floatValue"].Value!.GetValue<double>());

        undo.Undo();

        Assert.Empty(profile.Components);
        Assert.False(item.IsAdded);
        Assert.True(popup.AddCommand.CanExecute(item));

        undo.Redo();
        Assert.True(item.IsAdded);
    }

    [Fact]
    public void Executing_the_command_on_an_added_item_does_nothing()
    {
        var (popup, profile, undo) = Create();
        var item = popup.AllItems.First();
        popup.AddCommand.Execute(item);

        popup.AddCommand.Execute(item);

        Assert.Single(profile.Components);
        Assert.Equal(1, undo.UndoCount);
    }

    [Fact]
    public void Disposing_the_popup_stops_tracking_the_profile()
    {
        var (popup, profile, undo) = Create();
        var item = popup.AllItems.First();

        popup.Dispose();
        undo.Execute(VolumeProfileCommands.AddComponent(profile, item.TypeName));

        Assert.False(item.IsAdded);
    }

    [Fact]
    public void The_real_schema_offers_the_dummy_override_A_in_Post_processing()
    {
        // schema.json（ランタイムが書いたもの）の volumeOverrides。ダミーのオーバーライドは Release でも出し続ける（D-PH-15）。
        var schema = SampleScenes.LoadSchema();
        var (popup, _, _) = Create(schema);

        Assert.Contains(popup.Categories.Single(category => category.Name == "Post-processing").Items, item => item.TypeName == "DummyOverrideA");
        Assert.Equal("Dummy Override A", popup.AllItems.Single(item => item.TypeName == "DummyOverrideA").DisplayName);
    }
}

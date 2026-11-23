using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Selection;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-INS-06: Volume の Inspector の ViewModel。受け入れ条件 1（編集 → 保存 → 読み込みの往復で差分がない）と、
// Mode / Weight / Priority / Profile、オーバーライドの一覧、ALL / NONE、行ごとの override チェックの動き。
public class VolumeEditorViewModelTests
{
    private static double Number(JsonNode? node)
    {
        var value = node!.AsValue();
        return value.TryGetValue(out double number) ? number : value.GetValue<float>();
    }

    [Fact]
    public void Rows_follow_the_schema_order_and_the_profile_field_becomes_the_profile_row()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);

        Assert.Equal(
            ["Mode", "Shape", "Blend Distance", "Weight", "Priority", "Profile", "Center", "Size", "Radius", "Overrides"],
            rig.Editor.Rows.Select(row => row.Label));
        Assert.Same(rig.Editor.Profile, rig.Editor.Rows[5]);
        Assert.Same(rig.Editor.Overrides, rig.Editor.Rows[^1]);
    }

    [Fact]
    public void Local_only_rows_are_hidden_in_Global_mode_and_shown_in_Local_mode()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);

        Assert.False(rig.Editor.Field<EnumFieldViewModel>("shape").IsVisible);
        Assert.False(rig.Editor.Field<FloatFieldViewModel>("blendDistance").IsVisible);

        rig.Editor.Mode.Commit("Local");

        Assert.True(rig.Editor.Field<EnumFieldViewModel>("shape").IsVisible);
        Assert.True(rig.Editor.Field<FloatFieldViewModel>("blendDistance").IsVisible);
    }

    [Fact]
    public void Mode_weight_and_priority_edits_are_one_undo_step_each()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);

        rig.Editor.Mode.Commit("Local");
        rig.Editor.Weight.Commit(0.25f);
        rig.Editor.Priority.Commit(3f);

        Assert.Equal(3, rig.Undo.UndoCount);
        Assert.Equal("Local", rig.VolumeData.Get("mode")!.GetValue<string>());
        Assert.Equal(0.25, Number(rig.VolumeData.Get("weight")), 1e-6);
        Assert.Equal(3.0, Number(rig.VolumeData.Get("priority")), 1e-6);

        rig.Undo.Undo();
        rig.Undo.Undo();
        rig.Undo.Undo();

        Assert.Equal("Global", rig.VolumeData.Get("mode")!.GetValue<string>());
        Assert.Equal(1.0, Number(rig.VolumeData.Get("weight")), 1e-6);
        Assert.Equal(0.0, Number(rig.VolumeData.Get("priority")), 1e-6);
    }

    [Fact]
    public void Weight_is_a_slider_between_0_and_1()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);

        Assert.True(rig.Editor.Weight.IsSlider);
        Assert.Equal(0f, rig.Editor.Weight.Minimum);
        Assert.Equal(1f, rig.Editor.Weight.Maximum);
    }

    [Fact]
    public void Without_a_profile_there_are_no_overrides_and_nothing_to_add_or_clone()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);

        Assert.False(rig.Editor.Profile.HasProfile);
        Assert.Equal("None (Volume Profile)", rig.Editor.Profile.DisplayText);
        Assert.Empty(rig.Editor.Overrides.Components);
        Assert.False(rig.Editor.Overrides.CanAddOverride);
        Assert.Null(rig.Editor.Overrides.CreateAddOverride());
        Assert.True(rig.Editor.Profile.NewCommand.CanExecute(null));
        Assert.False(rig.Editor.Profile.CloneCommand.CanExecute(null));
    }

    [Fact]
    public void A_profile_path_whose_file_is_missing_shows_the_path_and_the_reason()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);

        rig.Undo.Execute(Core.Undo.SetFieldsCommand.Create(rig.Scene, rig.Entity.Id, "Volume", ("profile", JsonValue.Create("Assets/Missing.volumeprofile"))));

        Assert.False(rig.Editor.Profile.HasProfile);
        Assert.Equal("Assets/Missing.volumeprofile", rig.Editor.Profile.DisplayText);
        Assert.Contains("ファイルが無い", rig.Editor.Profile.Error);
        Assert.False(rig.Editor.Overrides.CanAddOverride);
    }

    [Fact]
    public void An_existing_profile_is_read_and_its_known_overrides_are_listed_in_file_order()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);

        Assert.True(rig.Editor.Profile.HasProfile);
        Assert.Equal("Sky", rig.Editor.Profile.DisplayText);
        Assert.Equal(["TestVolumeAll", "TestVolumeSecond"], rig.Editor.Overrides.Components.Select(component => component.TypeName));
        Assert.Equal(["Test Volume All", "Test Volume Second"], rig.Editor.Overrides.Components.Select(component => component.DisplayName));
        // 型情報に無い効果は、一覧に出さず、Profile には残す（保存で書き戻す）。
        Assert.Equal(3, rig.Profile.Components.Count);
        Assert.True(rig.Editor.Overrides.CanAddOverride);
    }

    [Fact]
    public void Parameter_rows_follow_the_schema_order_with_the_override_state_of_the_profile()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");

        Assert.Equal(
            ["Float Value", "Clamped Value", "Floor Value", "Tint", "Flag", "Quality", "Mask", "Response", "Center"],
            all.Parameters.Select(parameter => parameter.Label));
        Assert.Equal(
            [true, false, true, true, true, true, true, true, false], all.Parameters.Select(parameter => parameter.IsOverridden));
        Assert.Equal(all.Parameters.Select(parameter => parameter.IsOverridden), all.Parameters.Select(parameter => parameter.IsEnabled));
        Assert.IsType<FloatFieldViewModel>(all.Parameter("floatValue").ValueRow);
        Assert.IsType<ColorFieldViewModel>(all.Parameter("tint").ValueRow);
        Assert.IsType<BoolFieldViewModel>(all.Parameter("flag").ValueRow);
        Assert.IsType<EnumFieldViewModel>(all.Parameter("quality").ValueRow);
        Assert.IsType<VectorFieldViewModel>(all.Parameter("center").ValueRow);
        Assert.IsType<AssetReferenceFieldViewModel>(all.Parameter("mask").ValueRow);
        Assert.IsType<VolumeReadOnlyFieldViewModel>(all.Parameter("response").ValueRow);
        Assert.Equal("Ultra", ((EnumFieldViewModel)all.Parameter("quality").ValueRow).Value);
        Assert.Equal(2.5f, ((FloatFieldViewModel)all.Parameter("floatValue").ValueRow).Value);
    }

    [Fact]
    public void The_value_of_a_row_without_the_override_check_cannot_be_edited_and_the_check_enables_it()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");
        var clamped = all.Parameter("clampedValue");
        var row = (FloatFieldViewModel)clamped.ValueRow;
        var undoCount = rig.Undo.UndoCount;

        Assert.False(clamped.IsOverridden);
        Assert.False(clamped.IsEnabled);
        Assert.False(row.IsEnabled);
        row.Commit(1.5f);
        Assert.Equal(undoCount, rig.Undo.UndoCount);
        Assert.Equal(0.5, Number(rig.Profile.Find("TestVolumeAll")!.Parameters["clampedValue"].Value), 1e-6);

        var changed = new List<string?>();
        clamped.PropertyChanged += (_, e) => changed.Add(e.PropertyName);
        clamped.IsOverridden = true;

        Assert.True(clamped.IsEnabled);
        Assert.True(row.IsEnabled);
        Assert.Contains(nameof(VolumeParameterViewModel.IsEnabled), changed);
        Assert.Equal(undoCount + 1, rig.Undo.UndoCount);
        row.Commit(1.5f);
        Assert.Equal(1.5, Number(rig.Profile.Find("TestVolumeAll")!.Parameters["clampedValue"].Value), 1e-6);

        rig.Undo.Undo();
        rig.Undo.Undo();

        Assert.False(clamped.IsOverridden);
        Assert.False(row.IsEnabled);
        Assert.Equal(0.5, Number(rig.Profile.Find("TestVolumeAll")!.Parameters["clampedValue"].Value), 1e-6);
    }

    [Fact]
    public void Editing_a_value_changes_the_profile_in_memory_marks_it_unsaved_and_undoes_in_one_step()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var row = (FloatFieldViewModel)rig.Editor.Overrides.Component("TestVolumeAll").Parameter("floatValue").ValueRow;
        var profile = rig.Profile;
        Assert.False(profile.IsDirty);

        row.Commit(3f);

        Assert.Equal(3f, row.Value);
        Assert.Equal(3.0, Number(profile.Find("TestVolumeAll")!.Parameters["floatValue"].Value), 1e-6);
        Assert.True(profile.IsDirty);
        Assert.Equal("Sky*", rig.Editor.Profile.DisplayText);
        Assert.Contains(profile, rig.Tracker.DirtyAssets);
        Assert.Equal(1, rig.Undo.UndoCount);

        rig.Undo.Undo();

        Assert.Equal(2.5f, row.Value);
        Assert.Equal("Sky*", rig.Editor.Profile.DisplayText);

        rig.Undo.Redo();

        Assert.Equal(3f, row.Value);
    }

    [Fact]
    public void Values_are_rounded_to_the_schema_range()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");

        ((FloatFieldViewModel)all.Parameter("floorValue").ValueRow).Commit(-5f);

        Assert.Equal(1f, ((FloatFieldViewModel)all.Parameter("floorValue").ValueRow).Value);
    }

    [Fact]
    public void A_slider_drag_is_one_undo_step()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");
        all.Parameter("clampedValue").IsOverridden = true;
        var row = (FloatFieldViewModel)all.Parameter("clampedValue").ValueRow;
        var before = rig.Undo.UndoCount;

        row.BeginDrag();
        row.Drag(0.7f);
        row.Drag(1.1f);
        row.Drag(1.9f);
        Assert.Equal(1.9f, row.Value);
        Assert.Equal(before, rig.Undo.UndoCount);
        row.EndDrag(commit: true);

        Assert.Equal(before + 1, rig.Undo.UndoCount);
        rig.Undo.Undo();
        Assert.Equal(0.5f, row.Value);
        rig.Undo.Redo();
        Assert.Equal(1.9f, row.Value);
    }

    [Fact]
    public void Cancelling_a_slider_drag_restores_the_start_value_and_adds_no_undo_step()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var row = (FloatFieldViewModel)rig.Editor.Overrides.Component("TestVolumeAll").Parameter("floatValue").ValueRow;
        var before = rig.Undo.UndoCount;

        row.BeginDrag();
        row.Drag(0.1f);
        row.EndDrag(commit: false);

        Assert.Equal(2.5f, row.Value);
        Assert.Equal(before, rig.Undo.UndoCount);
    }

    [Fact]
    public void Other_value_kinds_are_edited_through_the_same_rows()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");

        ((BoolFieldViewModel)all.Parameter("flag").ValueRow).Commit(false);
        ((EnumFieldViewModel)all.Parameter("quality").ValueRow).Commit("Low");
        ((ColorFieldViewModel)all.Parameter("tint").ValueRow).Commit([0.1f, 0.2f, 0.3f, 0.4f]);
        var component = rig.Profile.Find("TestVolumeAll")!;

        Assert.False(component.Parameters["flag"].Value!.GetValue<bool>());
        Assert.Equal("Low", component.Parameters["quality"].Value!.GetValue<string>());
        Assert.Equal(0.3, Number(component.Parameters["tint"].Value![2]), 1e-6);
        Assert.Equal(3, rig.Undo.UndoCount);
    }

    [Fact]
    public void Texture_is_an_asset_reference_row_that_takes_a_drop_with_undo_and_still_shows_the_old_path_form()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");
        var mask = all.Parameter("mask");
        var response = all.Parameter("response");

        // 見本のファイルの Texture は前の形（パスの文字列）。.meta が無い（GUID に直せない）ので、値は残し、欄には「見つからない」を出す（元のパスはツールチップ）。
        var field = Assert.IsType<AssetReferenceFieldViewModel>(mask.ValueRow);
        Assert.Equal("Texture", field.AssetType);
        Assert.False(field.IsNone);
        Assert.Equal("Missing (Texture)", field.DisplayText);
        Assert.Equal("Assets/Textures/Mask.png", field.ToolTipText);
        Assert.Equal("2 keys", ((VolumeReadOnlyFieldViewModel)response.ValueRow).Text);

        var guid = AssetGuid.NewId();
        var dropped = new SDEngine.Editor.Core.Project.AssetDragData(guid, SDEngine.Editor.Core.Project.AssetDragData.MainAssetFileId, "Texture2D");
        Assert.True(field.CanAccept(dropped));
        Assert.False(field.CanAccept(new SDEngine.Editor.Core.Project.AssetDragData(guid, 0, "Material")));
        Assert.True(field.Drop(dropped));
        response.SetValue(VolumeSamples.Curve((0, 0, 0, 0)));

        var stored = Assert.IsType<JsonObject>(rig.Profile.Find("TestVolumeAll")!.Parameters["mask"].Value);
        Assert.Equal(guid.ToString(), stored["guid"]!.GetValue<string>());
        Assert.Equal(0, stored["fileID"]!.GetValue<long>());
        Assert.Equal("1 key", ((VolumeReadOnlyFieldViewModel)response.ValueRow).Text);
        Assert.Equal(2, rig.Undo.UndoCount);   // ドロップは Undo 1 回

        mask.SetValue(null);
        Assert.True(field.IsNone);
        Assert.Equal("None (Texture)", field.DisplayText);
        Assert.Equal(3, rig.Undo.UndoCount);

        rig.Undo.Undo();
        rig.Undo.Undo();
        rig.Undo.Undo();

        Assert.Equal("Missing (Texture)", field.DisplayText);
        Assert.Equal("2 keys", ((VolumeReadOnlyFieldViewModel)response.ValueRow).Text);
    }

    [Fact]
    public void Texture_picker_in_a_volume_lists_project_textures_and_assigns_one_with_its_name_and_undo()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        rig.WriteFile("Assets/Textures/Mask.png", "x");
        var database = rig.AttachCatalog();
        database.TryGetGuid("Assets/Textures/Mask.png", out var guid);
        var mask = rig.Editor.Overrides.Component("TestVolumeAll").Parameter("mask");
        var field = Assert.IsType<AssetReferenceFieldViewModel>(mask.ValueRow);

        var picker = field.CreatePicker();
        var item = Assert.Single(picker.Items, candidate => candidate.Name == "Mask");
        picker.Choose(item);

        var stored = Assert.IsType<JsonObject>(rig.Profile.Find("TestVolumeAll")!.Parameters["mask"].Value);
        Assert.Equal(guid.ToString(), stored["guid"]!.GetValue<string>());
        Assert.Equal("Mask", field.DisplayText);
        Assert.Equal(1, rig.Undo.UndoCount);
        rig.Undo.Undo();
        Assert.Equal("Missing (Texture)", field.DisplayText);
    }

    [Fact]
    public void A_texture_sub_asset_keeps_its_64_bit_file_id_in_the_profile_and_through_save_and_reload()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var field = Assert.IsType<AssetReferenceFieldViewModel>(rig.Editor.Overrides.Component("TestVolumeAll").Parameter("mask").ValueRow);
        var guid = AssetGuid.NewId();
        const long FileId = 9007199254740993;   // 2^53 + 1（double では表せない）

        Assert.True(field.Drop(new SDEngine.Editor.Core.Project.AssetDragData(guid, FileId, "Texture2D")));

        var stored = Assert.IsType<JsonObject>(rig.Profile.Find("TestVolumeAll")!.Parameters["mask"].Value);
        Assert.Equal(FileId, stored["fileID"]!.GetValue<long>());
        var again = VolumeProfileSerializer.Read(VolumeProfileSerializer.Write(rig.Profile), rig.Schema);
        Assert.Equal(FileId, again.Find("TestVolumeAll")!.Parameters["mask"].Value!["fileID"]!.GetValue<long>());
    }

    [Fact]
    public void A_texture_row_without_the_override_check_does_not_take_a_drop()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");
        var mask = all.Parameter("mask");
        mask.IsOverridden = false;
        var undoCount = rig.Undo.UndoCount;

        var field = Assert.IsType<AssetReferenceFieldViewModel>(mask.ValueRow);
        var dropped = new SDEngine.Editor.Core.Project.AssetDragData(AssetGuid.NewId(), 0, "Texture2D");

        Assert.False(field.CanAccept(dropped));
        Assert.False(field.Drop(dropped));
        Assert.Equal(undoCount, rig.Undo.UndoCount);
    }

    [Fact]
    public void Texture_and_curve_values_with_a_wrong_shape_are_rejected_without_changing_anything()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");

        Assert.Throws<ArgumentException>(() => all.Parameter("response").SetValue(JsonValue.Create(3)));

        Assert.Equal(0, rig.Undo.UndoCount);
        Assert.Equal("2 keys", ((VolumeReadOnlyFieldViewModel)all.Parameter("response").ValueRow).Text);
    }

    [Fact]
    public void ALL_and_NONE_switch_every_override_check_of_one_override_in_one_undo_step()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");
        var before = all.Parameters.Select(parameter => parameter.IsOverridden).ToArray();

        all.NoneCommand.Execute(null);

        Assert.All(all.Parameters, parameter => Assert.False(parameter.IsOverridden));
        Assert.All(all.Parameters, parameter => Assert.False(parameter.IsEnabled));
        Assert.Equal(1, rig.Undo.UndoCount);

        all.AllCommand.Execute(null);

        Assert.All(all.Parameters, parameter => Assert.True(parameter.IsOverridden));
        Assert.Equal(2, rig.Undo.UndoCount);
        // 別のオーバーライドには触れない
        Assert.True(rig.Editor.Overrides.Component("TestVolumeSecond").Parameter("strength").IsOverridden);

        rig.Undo.Undo();
        rig.Undo.Undo();

        Assert.Equal(before, all.Parameters.Select(parameter => parameter.IsOverridden));
    }

    [Fact]
    public void Reset_returns_every_parameter_and_the_active_check_to_the_schema_defaults_in_one_undo_step()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var second = rig.Editor.Overrides.Component("TestVolumeSecond");
        Assert.False(second.IsActive);

        second.ResetCommand.Execute(null);

        Assert.True(second.IsActive);
        Assert.False(second.Parameter("strength").IsOverridden);
        Assert.Equal(0f, ((FloatFieldViewModel)second.Parameter("strength").ValueRow).Value);
        Assert.Equal(1, rig.Undo.UndoCount);

        rig.Undo.Undo();

        Assert.False(second.IsActive);
        Assert.True(second.Parameter("strength").IsOverridden);
        Assert.Equal(0.75f, ((FloatFieldViewModel)second.Parameter("strength").ValueRow).Value);
    }

    [Fact]
    public void The_active_check_of_the_header_is_one_undo_step()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");
        Assert.True(all.IsActive);

        all.IsActive = false;

        Assert.False(rig.Profile.Find("TestVolumeAll")!.Active);
        Assert.Equal(1, rig.Undo.UndoCount);
        rig.Undo.Undo();
        Assert.True(all.IsActive);
    }

    [Fact]
    public void Remove_takes_the_override_out_of_the_list_and_Undo_puts_it_back_at_the_same_place()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");

        all.RemoveCommand.Execute(null);

        Assert.Equal(["TestVolumeSecond"], rig.Editor.Overrides.Components.Select(component => component.TypeName));
        Assert.Equal(["TestVolumeSecond", "UnknownEffect"], rig.Profile.Components.Select(component => component.TypeName));
        Assert.True(rig.Profile.IsDirty);

        rig.Undo.Undo();

        Assert.Equal(["TestVolumeAll", "TestVolumeSecond"], rig.Editor.Overrides.Components.Select(component => component.TypeName));
        Assert.Equal(2.5f, ((FloatFieldViewModel)rig.Editor.Overrides.Component("TestVolumeAll").Parameter("floatValue").ValueRow).Value);
    }

    [Fact]
    public void The_list_follows_Add_Override_and_its_Undo_and_keeps_the_view_models_of_the_others()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);
        rig.Editor.Profile.NewCommand.Execute(null);
        using var popup = rig.Editor.Overrides.CreateAddOverride()!;
        var item = popup.AllItems.Single(candidate => candidate.TypeName == "TestVolumeSecond");

        popup.AddCommand.Execute(item);
        var second = rig.Editor.Overrides.Component("TestVolumeSecond");
        popup.AddCommand.Execute(popup.AllItems.Single(candidate => candidate.TypeName == "TestVolumeAll"));

        Assert.Equal(["TestVolumeSecond", "TestVolumeAll"], rig.Editor.Overrides.Components.Select(component => component.TypeName));
        Assert.Same(second, rig.Editor.Overrides.Component("TestVolumeSecond"));
        // 追加した型は、型情報の既定値（override は外れている）
        Assert.All(rig.Editor.Overrides.Component("TestVolumeAll").Parameters, parameter => Assert.False(parameter.IsOverridden));

        rig.Undo.Undo();

        Assert.Equal(["TestVolumeSecond"], rig.Editor.Overrides.Components.Select(component => component.TypeName));
    }

    [Fact]
    public void The_help_of_an_override_without_a_manual_page_is_disabled_even_with_a_browser()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);

        var all = rig.Editor.Overrides.Component("TestVolumeAll");

        Assert.False(all.OpenHelpCommand.CanExecute(null));
        Assert.Empty(rig.Browser.OpenedUrls);
    }

    [Fact]
    public void New_creates_an_unsaved_profile_beside_the_scene_and_assigns_it_and_Undo_takes_it_back()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null, scenePath: "Assets/Scenes/Main.scene");

        rig.Editor.Profile.NewCommand.Execute(null);

        Assert.Equal("Assets/Scenes/Main/Global Volume Profile.volumeprofile", rig.ProfileValue);
        Assert.True(rig.Editor.Profile.HasProfile);
        Assert.Equal("Global Volume Profile*", rig.Editor.Profile.DisplayText);
        Assert.True(rig.Profile.IsDirty);
        Assert.Contains(rig.Profile, rig.Tracker.DirtyAssets);
        Assert.Empty(rig.Profile.Components);
        Assert.True(rig.Editor.Overrides.CanAddOverride);
        Assert.Equal(1, rig.Undo.UndoCount);
        var created = rig.Profile;

        rig.Undo.Undo();

        Assert.Equal(string.Empty, rig.ProfileValue);
        Assert.False(rig.Editor.Profile.HasProfile);
        Assert.False(rig.Editor.Overrides.CanAddOverride);
        Assert.False(rig.Tracker.HasDirty);

        rig.Undo.Redo();

        Assert.Same(created, rig.Profile);
        Assert.True(rig.Tracker.HasDirty);
    }

    [Fact]
    public void New_with_an_unsaved_scene_goes_directly_under_Assets_and_saving_writes_the_file()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);

        rig.Editor.Profile.NewCommand.Execute(null);

        Assert.Equal("Assets/Global Volume Profile.volumeprofile", rig.ProfileValue);
        Assert.False(File.Exists(rig.FullPath(rig.ProfileValue)));

        rig.Tracker.SaveAll();

        Assert.True(File.Exists(rig.FullPath("Assets/Global Volume Profile.volumeprofile")));
        Assert.False(rig.Tracker.HasDirty);
        Assert.Equal("Global Volume Profile", rig.Editor.Profile.DisplayText);
    }

    [Fact]
    public void New_does_not_overwrite_an_existing_file_and_numbers_the_name()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);
        rig.WriteFile("Assets/Global Volume Profile.volumeprofile", VolumeSamples.SampleText);

        rig.Editor.Profile.NewCommand.Execute(null);

        Assert.Equal("Assets/Global Volume Profile 1.volumeprofile", rig.ProfileValue);
    }

    [Fact]
    public void Clone_copies_the_overrides_into_the_same_folder_and_edits_to_the_copy_leave_the_original_alone()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var original = rig.Profile;

        rig.Editor.Profile.CloneCommand.Execute(null);

        Assert.Equal("Assets/Profiles/Sky 1.volumeprofile", rig.ProfileValue);
        Assert.NotSame(original, rig.Profile);
        Assert.True(rig.Profile.IsDirty);
        Assert.False(original.IsDirty);
        Assert.Equal(["TestVolumeAll", "TestVolumeSecond", "UnknownEffect"], rig.Profile.Components.Select(component => component.TypeName));
        Assert.Equal(["TestVolumeAll", "TestVolumeSecond"], rig.Editor.Overrides.Components.Select(component => component.TypeName));

        ((FloatFieldViewModel)rig.Editor.Overrides.Component("TestVolumeAll").Parameter("floatValue").ValueRow).Commit(9f);

        Assert.Equal(9.0, Number(rig.Profile.Find("TestVolumeAll")!.Parameters["floatValue"].Value), 1e-6);
        Assert.Equal(2.5, Number(original.Find("TestVolumeAll")!.Parameters["floatValue"].Value), 1e-6);

        rig.Undo.Undo();
        rig.Undo.Undo();

        Assert.Equal(VolumeFixtures.ProfilePath, rig.ProfileValue);
        Assert.Same(original, rig.Profile);
    }

    [Fact]
    public void Two_volumes_with_the_same_profile_path_share_one_profile()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);

        Assert.Same(rig.Store.Find(VolumeFixtures.ProfilePath), rig.Store.Find(@"Assets\Profiles\Sky.volumeprofile"));
        Assert.Same(rig.Profile, rig.Store.Find(VolumeFixtures.ProfilePath));
    }

    [Fact]
    public void The_profile_follows_a_path_change_made_by_undo_of_another_edit()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        rig.WriteFile("Assets/Profiles/Other.volumeprofile", VolumeSamples.SampleText);

        rig.Undo.Execute(Core.Undo.SetFieldsCommand.Create(rig.Scene, rig.Entity.Id, "Volume", ("profile", JsonValue.Create("Assets/Profiles/Other.volumeprofile"))));
        Assert.Equal("Other", rig.Editor.Profile.DisplayText);

        rig.Undo.Undo();
        Assert.Equal("Sky", rig.Editor.Profile.DisplayText);
        Assert.Equal(["TestVolumeAll", "TestVolumeSecond"], rig.Editor.Overrides.Components.Select(component => component.TypeName));
    }

    // 受け入れ条件 1: 編集 → 保存 → 読み込みの往復で差分がない
    [Fact]
    public void Edit_save_and_reload_round_trips_the_scene_fields_and_the_profile_without_a_difference()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null, scenePath: "Assets/Scenes/Main.scene");
        rig.Editor.Mode.Commit("Local");
        rig.Editor.Field<EnumFieldViewModel>("shape").Commit("Sphere");
        rig.Editor.Weight.Commit(0.375f);
        rig.Editor.Priority.Commit(2f);
        rig.Editor.Profile.NewCommand.Execute(null);
        using (var popup = rig.Editor.Overrides.CreateAddOverride()!)
        {
            popup.AddCommand.Execute(popup.AllItems.Single(item => item.TypeName == "TestVolumeAll"));
            popup.AddCommand.Execute(popup.AllItems.Single(item => item.TypeName == "TestVolumeSecond"));
        }
        var all = rig.Editor.Overrides.Component("TestVolumeAll");
        all.AllCommand.Execute(null);
        ((FloatFieldViewModel)all.Parameter("floatValue").ValueRow).Commit(1.25f);
        ((FloatFieldViewModel)all.Parameter("clampedValue").ValueRow).Commit(1.75f);
        ((ColorFieldViewModel)all.Parameter("tint").ValueRow).Commit([1.5f, 0.25f, 0.125f, 0.5f]);
        ((BoolFieldViewModel)all.Parameter("flag").ValueRow).Commit(true);
        ((EnumFieldViewModel)all.Parameter("quality").ValueRow).Commit("Ultra");
        ((VectorFieldViewModel)all.Parameter("center").ValueRow).Components[1].Commit(0.875f);
        all.Parameter("mask").SetValue(JsonValue.Create("Assets/Textures/Dirt.png"));
        all.Parameter("response").SetValue(VolumeSamples.Curve((0, 0, 0, 2), (0.5, 0.25, 1, 1), (1, 1, 2, 0)));
        var second = rig.Editor.Overrides.Component("TestVolumeSecond");
        second.IsActive = false;
        second.Parameter("strength").IsOverridden = true;
        ((FloatFieldViewModel)second.Parameter("strength").ValueRow).Commit(0.5f);
        var edited = rig.Profile;
        var profilePath = rig.ProfileValue;

        // 保存（シーンと Profile）
        var sceneYaml = Core.Data.SceneYaml.Write(rig.Scene, rig.Schema);
        rig.Tracker.SaveAll();

        // 読み込み直し: 新しい置き場でファイルから読む
        var store = new VolumeProfileStore(rig.Schema, rig.Root);
        var loaded = store.Find(profilePath, out var error);
        Assert.Null(error);
        Assert.NotNull(loaded);
        Assert.Null(VolumeSamples.Difference(edited, loaded!));
        Assert.False(loaded!.IsDirty);
        // 書き戻したファイルも同じ（保存 → 読み込み → 保存で差分がない）
        Assert.Equal(File.ReadAllText(rig.FullPath(profilePath)), VolumeProfileSerializer.Write(loaded));

        // シーンの Volume も、書いて読み直して同じ
        var entities = Core.Data.SceneYaml.Read(sceneYaml, rig.Schema);
        var volume = entities.Single().FindComponent("Volume")!;
        Assert.Equal("Local", volume.Get("mode")!.GetValue<string>());
        Assert.Equal("Sphere", volume.Get("shape")!.GetValue<string>());
        Assert.Equal(0.375, Number(volume.Get("weight")), 1e-6);
        Assert.Equal(2.0, Number(volume.Get("priority")), 1e-6);
        Assert.Equal(profilePath, volume.Get("profile")!.GetValue<string>());
        Assert.Equal(rig.VolumeData.Values.Count, volume.Values.Count);
        Assert.Empty(volume.Validate(rig.Schema));

        // 読み直した Profile を、新しい Inspector で見ても、同じ値の行が出る
        using var reopened = new VolumeFixtures.Rig(profilePath: null);
        reopened.WriteFile(profilePath, File.ReadAllText(rig.FullPath(profilePath)));
        reopened.Undo.Execute(Core.Undo.SetFieldsCommand.Create(reopened.Scene, reopened.Entity.Id, "Volume", ("profile", JsonValue.Create(profilePath))));
        var again = reopened.Editor.Overrides.Component("TestVolumeAll");
        Assert.Equal(1.25f, ((FloatFieldViewModel)again.Parameter("floatValue").ValueRow).Value);
        Assert.Equal("Ultra", ((EnumFieldViewModel)again.Parameter("quality").ValueRow).Value);
        Assert.Equal("3 keys", ((VolumeReadOnlyFieldViewModel)again.Parameter("response").ValueRow).Text);
        Assert.False(reopened.Editor.Overrides.Component("TestVolumeSecond").IsActive);
    }

    [Fact]
    public void The_custom_editor_is_chosen_only_when_the_context_has_the_schema_and_the_profile_store()
    {
        using var rig = new VolumeFixtures.Rig(profilePath: null);

        var withStore = InspectorViewModelBuilder.Build(rig.Schema, rig.VolumeData, rig.Context);
        var withoutStore = InspectorViewModelBuilder.Build(rig.Schema, rig.VolumeData, new ComponentEditContext(rig.Scene, rig.Entity.Id, rig.Undo, null));
        var withoutContext = InspectorViewModelBuilder.Build(rig.Schema, rig.VolumeData);

        Assert.IsType<VolumeEditorViewModel>(withStore.CustomEditor);
        Assert.Null(withoutStore.CustomEditor);
        Assert.Null(withoutContext.CustomEditor);
        // 使えないときは、型情報からの自動表示（profile は文字列の欄）
        Assert.Contains(withoutStore.Rows, row => row is StringFieldViewModel { Name: "profile" });
        withStore.Dispose();
        withoutStore.Dispose();
        withoutContext.Dispose();
    }

    [Fact]
    public void The_inspector_panel_shows_the_volume_editor_of_the_selected_entity()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var selection = new SelectionService();
        using var inspector = new InspectorViewModel(rig.Scene, selection, rig.Undo, rig.Schema, rig.Browser, rig.Store);

        selection.Set([rig.Entity.Id], rig.Entity.Id);

        Assert.NotNull(inspector.Volume);
        Assert.Equal(["Transform", "Volume"], inspector.Components.Select(component => component.TypeName));
        Assert.Equal(
            ["TestVolumeAll", "TestVolumeSecond"], inspector.Volume!.Overrides.Components.Select(component => component.TypeName));
        // enabled のチェックは、ヘッダのチェック（行ではない）
        Assert.DoesNotContain(inspector.Volume.Rows, row => row.Label == "Enabled");
    }

    [Fact]
    public void Disposing_the_editor_stops_listening_to_the_profile_and_the_scene()
    {
        var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var all = rig.Editor.Overrides.Component("TestVolumeAll");
        var changes = 0;
        ((INotifyPropertyChanged)all.Parameter("floatValue")).PropertyChanged += (_, _) => ++changes;
        var profile = rig.Profile;

        rig.Editor.Dispose();
        ((FloatFieldViewModel)all.Parameter("floatValue").ValueRow).Value = 1f;
        rig.Undo.Undo();

        Assert.Equal(0, changes);
        rig.Dispose();
    }

    [Fact]
    public void Row_view_models_are_inspector_rows()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);

        Assert.All(rig.Editor.Overrides.Component("TestVolumeAll").Rows, row => Assert.IsAssignableFrom<InspectorRowViewModel>(row));
        Assert.True(rig.Editor.Overrides.Component("TestVolumeAll").Rows.All(row => row.IsVisible));
    }
}

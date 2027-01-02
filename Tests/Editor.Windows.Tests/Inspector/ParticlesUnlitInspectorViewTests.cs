using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector.Material;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>Material の Inspector の画面: Lit と粒の両方に行が出る。Shader の ComboBox と Emission の欄が、Material に書く。</summary>
public sealed class ParticlesUnlitInspectorViewTests
{
    [Fact]
    public void Shader_combo_switches_the_material_and_the_rows() => StaTest.Run(() =>
    {
        var document = MaterialDocument.CreateLit("Floor_Lit");
        var undo = new UndoStack();
        ThemeInputPartsTests.EnsureThemedApplication();
        var host = new ContentControl { Content = MaterialInspectorRegistry.Create(document, undo) };
        host.Resources.MergedDictionaries.Add(new LitMaterialInspectorView());
        // Inspector と同じく、シェーダが変わったら、その場で ViewModel を作り直す。
        var shader = document.ShaderGuid;
        document.Changed += (_, _) =>
        {
            if (document.ShaderGuid != shader)
            {
                shader = document.ShaderGuid;
                var old = (MaterialInspectorViewModelBase)host.Content;
                host.Content = MaterialInspectorRegistry.Create(document, undo);
                old.Dispose();
            }
        };
        ThemeInputPartsTests.Host(host, _ =>
        {
            Assert.Single(ById<ComboBox>(host, "Inspector.Material.SurfaceType"));
            var combo = Assert.Single(ById<ComboBox>(host, "Inspector.Material.Shader"));
            Assert.Equal("Lit", combo.SelectedItem);

            combo.SelectedItem = "Particles/Unlit";
            host.UpdateLayout();

            Assert.Equal(ParticlesUnlitProperties.ShaderGuid, document.ShaderGuid);
            Assert.IsType<ParticlesUnlitMaterialInspectorViewModel>(host.Content);
            Assert.Empty(ById<ComboBox>(host, "Inspector.Material.SurfaceType"));
            Assert.Single(ById<ComboBox>(host, "Inspector.Material.BlendingMode"));
            Assert.Single(ById<TextBlock>(host, "Inspector.Material.BaseMap"));
            Assert.Equal("Particles/Unlit", Assert.Single(ById<ComboBox>(host, "Inspector.Material.Shader")).SelectedItem);

            var red = Assert.Single(ById<TextBox>(host, "Inspector.Material.Emission.R"));
            red.Text = "4";
            red.GetBindingExpression(TextBox.TextProperty)!.UpdateSource();

            Assert.Equal(new MaterialColor(4f, 0f, 0f, 1f), document.GetColor("_EmissionColor"));

            // MToon は .mat を変えず、選択は元の名前に戻る。
            var before = MaterialSerializer.Write(document);
            var particles = Assert.Single(ById<ComboBox>(host, "Inspector.Material.Shader"));
            particles.SelectedItem = "MToon";
            host.UpdateLayout();
            Assert.Equal(before, MaterialSerializer.Write(document));
            Assert.Equal("Particles/Unlit", particles.SelectedItem);
        });
    });

    [Fact]
    public void Soft_particles_rows_show_and_write() => StaTest.Run(() =>
    {
        var document = MaterialDocument.CreateParticlesUnlit("Smoke");
        ThemeInputPartsTests.EnsureThemedApplication();
        var host = new ContentControl { Content = MaterialInspectorRegistry.Create(document, new UndoStack()) };
        host.Resources.MergedDictionaries.Add(new LitMaterialInspectorView());
        ThemeInputPartsTests.Host(host, _ =>
        {
            Assert.DoesNotContain(ById<TextBox>(host, "Inspector.Material.SoftNearFade"), box => box.IsVisible);
            Assert.DoesNotContain(ById<TextBox>(host, "Inspector.Material.SoftFarFade"), box => box.IsVisible);

            Assert.Single(ById<CheckBox>(host, "Inspector.Material.SoftParticles")).IsChecked = true;
            host.UpdateLayout();

            Assert.Equal(1f, document.GetFloat("_SoftParticlesEnabled"));
            Assert.True(Assert.Single(ById<TextBox>(host, "Inspector.Material.SoftNearFade")).IsVisible);
            var far = Assert.Single(ById<TextBox>(host, "Inspector.Material.SoftFarFade"));
            Assert.True(far.IsVisible);
            Assert.Equal("1", far.Text);
            far.Text = "2.5";
            far.GetBindingExpression(TextBox.TextProperty)!.UpdateSource();

            Assert.Equal(2.5f, document.GetFloat("_SoftParticlesFarFadeDistance"));
        });
    });

    private static List<T> ById<T>(DependencyObject root, string automationId) where T : DependencyObject =>
        [.. Descendants<T>(root).Where(item => AutomationProperties.GetAutomationId(item) == automationId)];

    private static IEnumerable<T> Descendants<T>(DependencyObject root) where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); index++)
        {
            var child = VisualTreeHelper.GetChild(root, index);
            if (child is T match)
            {
                yield return match;
            }
            foreach (var inner in Descendants<T>(child))
            {
                yield return inner;
            }
        }
    }
}

using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>Animator の状態と遷移の Inspector の画面。本物の Inspector のパネルに出す。</summary>
public sealed class AnimatorInspectorViewTests
{
    private const string TransitionPrefix = "Inspector.AnimatorTransition.";

    private static readonly TransitionOwner s_owner = TransitionOwner.State(101);

    private static AnimatorControllerDocument Document()
    {
        return new AnimatorControllerDocument("Hero.controller", new AnimatorControllerData
        {
            Parameters =
            [
                new AnimatorParameterData { Name = "Count", Type = AnimatorParameterType.Int },
                new AnimatorParameterData { Name = "Speed", Type = AnimatorParameterType.Float },
            ],
            States =
            [
                new AnimatorStateData
                {
                    FileId = 101,
                    Name = "Idle",
                    Transitions =
                    [
                        new AnimatorTransitionData
                        {
                            FileId = 201,
                            Destination = 102,
                            Conditions =
                            [
                                new AnimatorConditionData("Count", AnimatorConditionMode.Equals, 3),
                                new AnimatorConditionData("Speed", AnimatorConditionMode.Greater, 3),
                            ],
                        },
                    ],
                },
                new AnimatorStateData { FileId = 102, Name = "Walk" },
            ],
        });
    }

    private static void Show(AnimatorGraphInspectorViewModel model, Action<InspectorPanel> check)
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        using var inspector = new InspectorViewModel(new SceneDocument(), new SelectionService(), new UndoStack(), schema);
        inspector.ShowAnimatorSelection(model);
        var panel = new InspectorPanel { DataContext = new InspectorPanelViewModel(inspector) };
        ThemeInputPartsTests.Host(panel, _ => check(panel));
    }

    private static T Find<T>(DependencyObject root, string id)
        where T : FrameworkElement
    {
        return Descendants<T>(root).Single(element => AutomationProperties.GetAutomationId(element) == id);
    }

    private static IEnumerable<T> Descendants<T>(DependencyObject root)
    {
        for (var i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
        {
            var child = VisualTreeHelper.GetChild(root, i);
            if (child is T found)
            {
                yield return found;
            }
            foreach (var inner in Descendants<T>(child))
            {
                yield return inner;
            }
        }
    }

    private static void Type(TextBox box, string text)
    {
        box.Focus();
        box.SelectAll();
        foreach (var character in text)
        {
            TextCompositionManager.StartComposition(new TextComposition(InputManager.Current, box, character.ToString()));
        }
        box.GetBindingExpression(TextBox.TextProperty)!.UpdateSource();
    }

    [Fact]
    public void IntegerThresholdField_DropsTheDot() => StaTest.Run(() =>
    {
        var document = Document();
        var model = new AnimatorTransitionInspectorViewModel(document, new UndoStack(), s_owner, 201);
        Show(model, panel =>
        {
            var count = Find<TextBox>(panel, TransitionPrefix + "Conditions.0.Threshold");
            var speed = Find<TextBox>(panel, TransitionPrefix + "Conditions.1.Threshold");
            float Saved(int index) => document.Data.States[0].Transitions[0].Conditions[index].Threshold;

            Type(count, "1.5");
            Assert.Equal(15, Saved(0));
            Type(count, "-1.5");
            Assert.Equal(-15, Saved(0));
            Type(speed, "1.5");
            Assert.Equal(1.5f, Saved(1));

            // 打った文字でなければ、小数も通す。値は切り捨て、欄も切り捨てた値に戻る。
            count.Text = "1.5";
            count.GetBindingExpression(TextBox.TextProperty)!.UpdateSource();
            Assert.Equal(1, Saved(0));
            Assert.Equal("1", count.Text);
        });
    });

    [Fact]
    public void RefusedText_IsReplacedByTheValue() => StaTest.Run(() =>
    {
        var model = new AnimatorTransitionInspectorViewModel(Document(), new UndoStack(), s_owner, 201);
        Show(model, panel =>
        {
            var duration = Find<TextBox>(panel, TransitionPrefix + "Duration");
            foreach (var (text, expected) in new[] { ("NaN", "0.25"), ("-1", "0"), ("-2", "0") })
            {
                duration.Text = text;
                duration.GetBindingExpression(TextBox.TextProperty)!.UpdateSource();
                Assert.Equal(expected, duration.Text);
            }
        });
    });

    [Fact]
    public void ReplacingTheChoices_KeepsTheComboBoxSelection() => StaTest.Run(() =>
    {
        var document = Document();
        var undo = new UndoStack();
        var model = new AnimatorTransitionInspectorViewModel(document, undo, s_owner, 201);
        Show(model, panel =>
        {
            var destination = Find<ComboBox>(panel, TransitionPrefix + "Destination");
            var parameter = Find<ComboBox>(panel, TransitionPrefix + "Conditions.1.Parameter");
            var mode = Find<ComboBox>(panel, TransitionPrefix + "Conditions.0.Mode");
            Assert.Equal((1, 1, 2), (destination.SelectedIndex, parameter.SelectedIndex, mode.SelectedIndex));

            undo.Execute(AnimatorControllerCommands.Set(document, "Test", data => AnimatorControllerEdit.AddParameter(
                AnimatorControllerEdit.AddState(data, new AnimatorStateData { FileId = 103, Name = "Run" }), new AnimatorParameterData { Name = "New" })));
            Assert.Equal((4, 3), (destination.Items.Count, parameter.Items.Count));
            Assert.Equal((1, 1, 2), (destination.SelectedIndex, parameter.SelectedIndex, mode.SelectedIndex));
            Assert.Equal(1, undo.UndoCount);

            Find<ComboBox>(panel, TransitionPrefix + "Conditions.0.Parameter").SelectedIndex = 1;
            Assert.Equal(2, undo.UndoCount);
            Assert.Equal((2, 0), (mode.Items.Count, mode.SelectedIndex));
            Assert.Equal("Greater", mode.SelectionBoxItem);

            // 選んでいる文字が消えて、添字が同じとき。
            undo.Execute(AnimatorControllerCommands.Set(
                document, "Test", data => AnimatorControllerEdit.SetState(data, 102, state => state with { Name = "Jog" })));
            undo.Execute(AnimatorControllerCommands.Set(document, "Test", data => AnimatorControllerEdit.RenameParameter(data, "Speed", "Velocity")));
            Assert.Equal((1, "Jog"), (destination.SelectedIndex, destination.SelectionBoxItem));
            Assert.Equal((1, "Velocity"), (parameter.SelectedIndex, parameter.SelectionBoxItem));
            Assert.Equal(4, undo.UndoCount);
        });
    });

    [Fact]
    public void StateInspector_ListsItsTransitions() => StaTest.Run(() =>
    {
        List<long> chosen = [];
        var model = new AnimatorStateInspectorViewModel(Document(), new UndoStack(), 101, null, (_, fileId) => chosen.Add(fileId));
        Show(model, panel =>
        {
            Assert.Equal("Idle", Find<TextBox>(panel, "Inspector.AnimatorState.Name").Text);
            Assert.Equal("None", Find<TextBlock>(panel, "Inspector.AnimatorState.Motion").Text);
            var row = Find<ListBoxItem>(panel, "Inspector.AnimatorState.Transitions.0");
            Assert.Equal("Idle → Walk", AutomationProperties.GetName(row));
            row.IsSelected = true;
            Assert.Equal([201L], chosen);
        });
    });
}

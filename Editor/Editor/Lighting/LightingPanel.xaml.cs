using System.Globalization;
using System.Windows.Controls;
using System.Windows.Input;
using SDEngine.Editor.Core.Lighting;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Lighting;

/// <summary>Lighting ウィンドウの画面（FR-LGT-01）。ViewModel は <see cref="LightingViewModel"/>。</summary>
[EditorPanelView(typeof(LightingViewModel))]
public partial class LightingPanel : UserControl
{
    private bool _updating;

    public LightingPanel()
    {
        InitializeComponent();
        DataContextChanged += (_, e) =>
        {
            if (e.OldValue is LightingViewModel old)
            {
                old.PropertyChanged -= OnModelChanged;
            }
            if (e.NewValue is LightingViewModel model)
            {
                model.PropertyChanged += OnModelChanged;
                Show(model);
            }
        };
    }

    private void OnModelChanged(object? sender, System.ComponentModel.PropertyChangedEventArgs e)
    {
        if (sender is LightingViewModel model)
        {
            Show(model);
        }
    }

    // モデルの値を部品へ写す。ComboBox の候補の選択を写すときは、変更の通知で値を書き戻さない。
    private void Show(LightingViewModel model)
    {
        _updating = true;
        SunCombo.ItemsSource = model.SunOptions;
        SunCombo.SelectedItem = model.SunOptions.FirstOrDefault(o => o.FileId == model.SunSourceFileId);
        SunCombo.Text = model.SunSourceText;
        AmbientBox.Text = model.EnvironmentIntensity.ToString("R", CultureInfo.InvariantCulture);
        ReflectionBox.Text = model.ReflectionIntensity.ToString("R", CultureInfo.InvariantCulture);
        _updating = false;
    }

    private void OnSunChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!_updating && DataContext is LightingViewModel model && SunCombo.SelectedItem is SunOption option)
        {
            model.SetSunSource(option.FileId);
        }
    }

    private void OnAmbientCommit(object sender, System.Windows.RoutedEventArgs e) => Commit(AmbientBox, (m, v) => m.SetEnvironmentIntensity(v));

    private void OnReflectionCommit(object sender, System.Windows.RoutedEventArgs e) => Commit(ReflectionBox, (m, v) => m.SetReflectionIntensity(v));

    private void OnAmbientKey(object sender, KeyEventArgs e) => CommitOnEnter(e, AmbientBox, (m, v) => m.SetEnvironmentIntensity(v));

    private void OnReflectionKey(object sender, KeyEventArgs e) => CommitOnEnter(e, ReflectionBox, (m, v) => m.SetReflectionIntensity(v));

    private void CommitOnEnter(KeyEventArgs e, TextBox box, Action<LightingViewModel, float> set)
    {
        if (e.Key == Key.Enter)
        {
            Commit(box, set);
        }
    }

    // 数として読めないときは、今の値へ戻す。範囲外はモデルが収める。
    private void Commit(TextBox box, Action<LightingViewModel, float> set)
    {
        if (_updating || DataContext is not LightingViewModel model)
        {
            return;
        }
        if (float.TryParse(box.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out var value))
        {
            set(model, value);
        }
        Show(model);
    }
}

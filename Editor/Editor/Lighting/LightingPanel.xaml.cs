using System.Globalization;
using System.Windows.Controls;
using System.Windows.Input;
using SDEngine.Editor.Core.Lighting;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Lighting;

/// <summary>Lighting ウィンドウの画面。ViewModel は <see cref="LightingViewModel"/>。</summary>
[EditorPanelView(typeof(LightingViewModel))]
public partial class LightingPanel : UserControl
{
    private bool _updating;
    private bool _dragging;

    public LightingPanel()
    {
        InitializeComponent();
        // 範囲は EnvironmentSettings の定数を 1 か所の元にする（XAML の x:Static は float を double に変えられない）。
        AmbientSlider.Maximum = SDEngine.Editor.Core.Data.EnvironmentSettings.MaxAmbientIntensity;
        ReflectionSlider.Maximum = SDEngine.Editor.Core.Data.EnvironmentSettings.MaxReflectionIntensity;
        DataContextChanged += (_, e) =>
        {
            if (e.OldValue is LightingViewModel old)
            {
                old.PropertyChanged -= OnModelChanged;
                old.RealtimeGi.IsActive = false;
                old.ActiveOverride.IsActive = false;
            }
            if (e.NewValue is LightingViewModel model)
            {
                model.PropertyChanged += OnModelChanged;
                Show(model);
                UpdateRealtimeGiActive();
            }
        };
    }

    private bool _loaded;

    // Realtime GI の節は、開いていて、パネルが画面にあるあいだだけ GI パネルを購読する（D-DOC-122）。
    private void OnLoaded(object sender, System.Windows.RoutedEventArgs e)
    {
        _loaded = true;
        UpdateRealtimeGiActive();
    }

    private void OnUnloaded(object sender, System.Windows.RoutedEventArgs e)
    {
        _loaded = false;
        UpdateRealtimeGiActive();
    }

    private void OnRealtimeGiExpandedChanged(object sender, System.Windows.RoutedEventArgs e) => UpdateRealtimeGiActive();

    private void UpdateRealtimeGiActive()
    {
        if (DataContext is LightingViewModel model)
        {
            model.RealtimeGi.IsActive = _loaded && RealtimeGiExpander.IsExpanded;
            // Active Override の節も、開いていて、パネルが画面にあるあいだだけ Volume パネルを購読する（FR-LGT-03）。
            model.ActiveOverride.IsActive = _loaded && ActiveOverrideExpander.IsExpanded;
        }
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
        AmbientSlider.Value = model.EnvironmentIntensity;
        ReflectionSlider.Value = model.ReflectionIntensity;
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

    // スライダーは、ドラッグの間は値を書かず、離したときに 1 回だけ書く（Undo を 1 回にする）。UIA の値の設定など、ドラッグでない変更はすぐ書く。
    private void OnDragStarted(object sender, System.Windows.Controls.Primitives.DragStartedEventArgs e) => _dragging = true;

    private void OnAmbientSlider(object sender, System.Windows.RoutedEventArgs e) => CommitSlider(AmbientSlider, (m, v) => m.SetEnvironmentIntensity(v));

    private void OnReflectionSlider(object sender, System.Windows.RoutedEventArgs e) => CommitSlider(ReflectionSlider, (m, v) => m.SetReflectionIntensity(v));

    private void OnAmbientDragCompleted(object sender, System.Windows.Controls.Primitives.DragCompletedEventArgs e) => EndDrag(AmbientSlider, (m, v) => m.SetEnvironmentIntensity(v));

    private void OnReflectionDragCompleted(object sender, System.Windows.Controls.Primitives.DragCompletedEventArgs e) => EndDrag(ReflectionSlider, (m, v) => m.SetReflectionIntensity(v));

    private void EndDrag(Slider slider, Action<LightingViewModel, float> set)
    {
        _dragging = false;
        CommitSlider(slider, set);
    }

    private void CommitSlider(Slider slider, Action<LightingViewModel, float> set)
    {
        if (_updating || _dragging || DataContext is not LightingViewModel model)
        {
            return;
        }
        set(model, (float)slider.Value);
        Show(model);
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

// One volume row, following a MixerRow.

using System.ComponentModel;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using VmxDeck.Kit;

namespace VmxDeck.Mixer;

/// <summary>Shows a <see cref="MixerRow"/> and sends the user's changes to it.</summary>
public sealed partial class MixerRowView
{
    private MixerRow? _row;
    private bool _syncing;
    private bool _dragging;

    /// <summary>Creates an empty row; set <see cref="Row"/>.</summary>
    public MixerRowView()
    {
        InitializeComponent();
        // The slider handles its own pointer events, so listen to handled ones.
        VolumeSlider.AddHandler(PointerPressedEvent, new PointerEventHandler((_, _) => _dragging = true), handledEventsToo: true);
        VolumeSlider.AddHandler(PointerReleasedEvent, new PointerEventHandler((_, _) => EndDrag()), handledEventsToo: true);
        VolumeSlider.AddHandler(PointerCaptureLostEvent, new PointerEventHandler((_, _) => EndDrag()), handledEventsToo: true);
    }

    /// <summary>The row shown.</summary>
    public MixerRow? Row
    {
        get => _row;
        set
        {
            if (ReferenceEquals(value, _row))
            {
                return;
            }
            if (_row is not null)
            {
                _row.PropertyChanged -= OnRowChanged;
            }
            _row = value;
            if (_row is not null)
            {
                _row.PropertyChanged += OnRowChanged;
                ShowAll();
            }
        }
    }

    private void ShowAll()
    {
        if (_row is null)
        {
            return;
        }
        _syncing = true;
        try
        {
            Title.Text = _row.IsDevice ? "" : _row.Title;
            Title.Visibility = _row.IsDevice ? Visibility.Collapsed : Visibility.Visible;
            VolumeSlider.Value = _row.Volume;
            VolumeSlider.IsEnabled = _row.IsControllable;
            MuteButton.IsEnabled = _row.IsControllable;
            Percent.Text = _row.Percent;
            ShowMute();
            ShowPeak();
            _ = ShowIconAsync();
        }
        finally
        {
            _syncing = false;
        }
    }

    private void OnRowChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (_row is null)
        {
            return;
        }
        _syncing = true;
        try
        {
            switch (e.PropertyName)
            {
                case nameof(MixerRow.Peak):
                    ShowPeak();
                    break;
                case nameof(MixerRow.Volume):
                    // A slider being dragged keeps the user's value.
                    if (!_dragging)
                    {
                        VolumeSlider.Value = _row.Volume;
                    }
                    break;
                case nameof(MixerRow.Percent):
                    Percent.Text = _row.Percent;
                    break;
                case nameof(MixerRow.IsMuted):
                    ShowMute();
                    break;
                default:
                    ShowAll();
                    break;
            }
        }
        finally
        {
            _syncing = false;
        }
    }

    private void ShowMute()
    {
        var muted = _row?.IsMuted ?? false;
        var isDevice = _row?.IsDevice ?? true;
        if (isDevice)
        {
            Glyph.Glyph = muted ? "\uE74F" : "\uE767";
        }
        MutedBadge.Visibility = muted && !isDevice ? Visibility.Visible : Visibility.Collapsed;
        VolumeSlider.Opacity = muted ? 0.5 : 1.0;
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(
            MuteButton, (muted ? "Unmute " : "Mute ") + (_row?.IsDevice == true ? "device" : _row?.Title));
    }

    private void ShowPeak()
    {
        var peak = _row?.Peak ?? 0.0;
        MeterFill.Width = Math.Max(0.0, MeterTrack.ActualWidth * peak / 100.0);
    }

    private async Task ShowIconAsync()
    {
        if (_row is null || _row.IsDevice)
        {
            AppIcon.Visibility = Visibility.Collapsed;
            Glyph.Visibility = Visibility.Visible;
            return;
        }
        var row = _row;
        var source = await SessionIcons.LoadAsync(row.IconPath, row.ProcessId);
        if (!ReferenceEquals(row, _row))
        {
            return;
        }
        AppIcon.Source = source;
        AppIcon.Visibility = source is null ? Visibility.Collapsed : Visibility.Visible;
        // Without an icon an app shows the generic app glyph.
        Glyph.Glyph = "\uE7C3";
        Glyph.Visibility = source is null ? Visibility.Visible : Visibility.Collapsed;
    }

    private void OnSliderChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (!_syncing && _row is not null)
        {
            _row.Volume = e.NewValue;
        }
    }

    private void OnMuteClick(object sender, RoutedEventArgs e)
    {
        if (_row is not null)
        {
            _row.IsMuted = !_row.IsMuted;
        }
    }

    private void OnMeterSizeChanged(object sender, SizeChangedEventArgs e) => ShowPeak();

    private void EndDrag()
    {
        _dragging = false;
        // Show where the mixer really ended up.
        if (_row is not null)
        {
            _syncing = true;
            VolumeSlider.Value = _row.Volume;
            _syncing = false;
        }
    }
}

using System.Globalization;
using System.Windows;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Media.Animation;

namespace WitherServerManager;

public static class ControlAppearance
{
    public static readonly DependencyProperty IconProperty = DependencyProperty.RegisterAttached(
        "Icon", typeof(Geometry), typeof(ControlAppearance), new PropertyMetadata(null));
    public static Geometry? GetIcon(DependencyObject control) => (Geometry?)control.GetValue(IconProperty);
    public static void SetIcon(DependencyObject control, Geometry? value) => control.SetValue(IconProperty, value);

    public static readonly DependencyProperty IconSizeProperty = DependencyProperty.RegisterAttached(
        "IconSize", typeof(double), typeof(ControlAppearance), new PropertyMetadata(16d));
    public static double GetIconSize(DependencyObject control) => (double)control.GetValue(IconSizeProperty);
    public static void SetIconSize(DependencyObject control, double value) => control.SetValue(IconSizeProperty, value);

    public static readonly DependencyProperty IconBrushProperty = DependencyProperty.RegisterAttached(
        "IconBrush", typeof(Brush), typeof(ControlAppearance), new PropertyMetadata(Brushes.White));
    public static Brush GetIconBrush(DependencyObject control) => (Brush)control.GetValue(IconBrushProperty);
    public static void SetIconBrush(DependencyObject control, Brush value) => control.SetValue(IconBrushProperty, value);

    public static readonly DependencyProperty RadiusProperty = DependencyProperty.RegisterAttached(
        "Radius", typeof(CornerRadius), typeof(ControlAppearance), new PropertyMetadata(new CornerRadius(11)));
    public static CornerRadius GetRadius(DependencyObject control) => (CornerRadius)control.GetValue(RadiusProperty);
    public static void SetRadius(DependencyObject control, CornerRadius value) => control.SetValue(RadiusProperty, value);

    public static readonly DependencyProperty HoverTintProperty = DependencyProperty.RegisterAttached(
        "HoverTint", typeof(Brush), typeof(ControlAppearance), new PropertyMetadata(Brushes.Transparent));
    public static Brush GetHoverTint(DependencyObject control) => (Brush)control.GetValue(HoverTintProperty);
    public static void SetHoverTint(DependencyObject control, Brush value) => control.SetValue(HoverTintProperty, value);

    public static readonly DependencyProperty PlaceholderProperty = DependencyProperty.RegisterAttached(
        "Placeholder", typeof(string), typeof(ControlAppearance), new PropertyMetadata(""));
    public static string GetPlaceholder(DependencyObject control) => (string)control.GetValue(PlaceholderProperty);
    public static void SetPlaceholder(DependencyObject control, string value) => control.SetValue(PlaceholderProperty, value);

    internal static void Reveal(FrameworkElement surface, int milliseconds = 160)
    {
        if (!SystemParameters.ClientAreaAnimation || !surface.IsLoaded) return;
        var duration = TimeSpan.FromMilliseconds(milliseconds);
        surface.BeginAnimation(UIElement.OpacityProperty, new DoubleAnimation(0.83, 1, duration)
        {
            EasingFunction = new QuadraticEase { EasingMode = EasingMode.EaseOut },
            FillBehavior = FillBehavior.Stop
        });
    }
}

public sealed class ItemIconConverter : IValueConverter
{
    public object? Convert(object value, Type targetType, object parameter, CultureInfo culture) =>
        value is DependencyObject item
            ? parameter is "brush" ? ControlAppearance.GetIconBrush(item) : ControlAppearance.GetIcon(item)
            : null;

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture) => Binding.DoNothing;
}

public sealed class SystemMotionStates : VisualStateManager
{
    protected override bool GoToStateCore(FrameworkElement control, FrameworkElement stateGroupsRoot, string stateName,
        VisualStateGroup? group, VisualState? state, bool useTransitions) =>
        group is not null && state is not null &&
        base.GoToStateCore(control, stateGroupsRoot, stateName, group, state, useTransitions && SystemParameters.ClientAreaAnimation);
}

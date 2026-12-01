using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace WitherServerManager;

public sealed class WindowSurface : Grid
{
    public static readonly DependencyProperty CornerRadiusProperty = DependencyProperty.Register(
        nameof(CornerRadius), typeof(CornerRadius), typeof(WindowSurface),
        new FrameworkPropertyMetadata(new CornerRadius(), (element, _) => ((WindowSurface)element).UpdateClip()));

    public CornerRadius CornerRadius
    {
        get => (CornerRadius)GetValue(CornerRadiusProperty);
        set => SetValue(CornerRadiusProperty, value);
    }

    protected override void OnRenderSizeChanged(SizeChangedInfo sizeInfo)
    {
        base.OnRenderSizeChanged(sizeInfo);
        UpdateClip();
    }

    void UpdateClip()
    {
        double radius = CornerRadius.TopLeft;
        Clip = radius == 0 ? null : new RectangleGeometry(new Rect(RenderSize), radius, radius);
    }
}

using System.Windows;
using System.Windows.Media;

namespace WitherServerManager;

public sealed class ResourceGraph : FrameworkElement
{
    public static readonly DependencyProperty SamplesProperty = DependencyProperty.Register(
        nameof(Samples), typeof(IReadOnlyList<double>), typeof(ResourceGraph), new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty StrokeProperty = DependencyProperty.Register(
        nameof(Stroke), typeof(Brush), typeof(ResourceGraph), new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty GridLineProperty = DependencyProperty.Register(
        nameof(GridLine), typeof(Brush), typeof(ResourceGraph), new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.AffectsRender));

    public IReadOnlyList<double>? Samples { get => (IReadOnlyList<double>?)GetValue(SamplesProperty); set => SetValue(SamplesProperty, value); }
    public Brush? Stroke { get => (Brush?)GetValue(StrokeProperty); set => SetValue(StrokeProperty, value); }
    public Brush? GridLine { get => (Brush?)GetValue(GridLineProperty); set => SetValue(GridLineProperty, value); }

    protected override void OnRender(DrawingContext drawing)
    {
        var (width, height) = (ActualWidth, ActualHeight);
        if (width <= 4 || height <= 4) return;
        var grid = new Pen(GridLine, 1);
        drawing.PushOpacity(.62);
        for (int line = 0; line <= 3; line++)
        {
            double y = 1 + line * (height - 2) / 3;
            drawing.DrawLine(grid, new(1, y), new(width - 1, y));
        }
        for (int line = 0; line <= 6; line++)
        {
            double x = 1 + line * (width - 2) / 6;
            drawing.DrawLine(grid, new(x, 1), new(x, height - 1));
        }
        drawing.Pop();

        if (Samples is not { Count: > 0 } samples || Stroke is not { } stroke) return;
        Point PointAt(int index) => new(width - 2 - (samples.Count - 1 - index) * (width - 4) / 59,
            height - 2 - Math.Clamp(samples[index], 0, 1) * (height - 4));
        if (samples.Count == 1)
        {
            drawing.DrawEllipse(stroke, null, PointAt(0), 1.5, 1.5);
            return;
        }

        var points = Enumerable.Range(0, samples.Count).Select(PointAt).ToArray();
        var area = new StreamGeometry();
        using (var path = area.Open())
        {
            path.BeginFigure(new(points[0].X, height - 1), true, true);
            path.PolyLineTo(points, true, false);
            path.LineTo(new(points[^1].X, height - 1), true, false);
        }
        drawing.PushOpacity(.12);
        drawing.DrawGeometry(stroke, null, area);
        drawing.Pop();

        var curve = new StreamGeometry();
        using (var path = curve.Open())
        {
            path.BeginFigure(points[0], false, false);
            path.PolyLineTo(points[1..], true, false);
        }
        drawing.DrawGeometry(null, new(stroke, 1.3), curve);
    }
}

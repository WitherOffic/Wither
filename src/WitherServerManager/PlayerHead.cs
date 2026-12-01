using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace WitherServerManager;

public sealed class PlayerHead : Image
{
    static readonly BitmapSource Placeholder = CreatePlaceholder();
    int change;

    public PlayerHead()
    {
        Source = Placeholder;
        Loaded += (_, _) => LoadFace();
        Unloaded += (_, _) => change++;
        DataContextChanged += (_, _) => LoadFace();
    }

    async void LoadFace()
    {
        var request = ++change;
        Source = Placeholder;
        if (!IsLoaded || DataContext is not string player || Window.GetWindow(this) is not MainWindow manager) return;
        var face = await manager.PlayerHeads.GetAsync(player);
        if (face is not null && IsLoaded && request == change) Source = face;
    }

    static BitmapSource CreatePlaceholder()
    {
        Color[] colors = [Color.FromRgb(34, 57, 48), Color.FromRgb(54, 91, 73), Color.FromRgb(163, 187, 157),
            Color.FromRgb(96, 128, 104), Color.FromRgb(31, 51, 52)];
        string[] pixels = ["00111100", "01222210", "12222221", "12222221", "12422421", "12222221", "01333310", "00111100"];
        var bytes = pixels.SelectMany(row => row.SelectMany(pixel =>
        {
            var tint = colors[pixel - '0'];
            return new[] { tint.B, tint.G, tint.R, tint.A };
        })).ToArray();
        var bitmap = BitmapSource.Create(8, 8, 96, 96, PixelFormats.Bgra32, null, bytes, 32);
        bitmap.Freeze();
        return bitmap;
    }
}

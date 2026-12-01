using System.Windows.Media.Imaging;

namespace WitherServerManager;

public partial class MainWindow
{
    readonly ModArtworkLookup modArtwork;
    CancellationTokenSource? artworkLoad;

    void CancelModArtwork()
    {
        artworkLoad?.Cancel();
        artworkLoad = null;
    }

    void LoadModArtwork(ServerView item, string working, IEnumerable<ModFile> entries)
    {
        if (artworkLoad is not null) return;
        var missing = entries.Where(mod => mod.Artwork.Image is null).ToArray();
        if (missing.Length == 0) return;
        var source = new CancellationTokenSource();
        artworkLoad = source;
        _ = LoadAsync();

        async Task LoadAsync()
        {
            using (source)
            {
                var ct = source.Token;
                var progress = new Progress<(ModFile Mod, BitmapSource Image)>(cover =>
                {
                    if (!ct.IsCancellationRequested && view.Selected == item && Tabs.SelectedItem == ModsTab)
                        cover.Mod.Artwork.Image = cover.Image;
                });
                try { await Task.Run(() => modArtwork.LoadAsync(item.Model, working, missing, progress, ct), ct); }
                catch (OperationCanceledException) when (ct.IsCancellationRequested) { }
                catch (Exception ex) when (ex is System.IO.IOException or FormatException or InvalidOperationException or
                    UnauthorizedAccessException or NotSupportedException or System.Runtime.InteropServices.ExternalException or
                    DllNotFoundException or BadImageFormatException or TypeInitializationException)
                {
                    try { storage.Log($"Обложки модов: {ex.Message}"); }
                    catch (Exception error) when (error is System.IO.IOException or UnauthorizedAccessException) { }
                }
                finally { if (artworkLoad == source) artworkLoad = null; }
            }
        }
    }
}

using System.IO;
using System.Text;
using System.Text.Json;
using System.Windows;
using System.Windows.Media.Imaging;
using SkiaSharp;
using WitherServerManager;

internal static class PlayerHeadChecks
{
    static readonly byte[] Base = [51, 82, 119, 255], Overlay = [33, 118, 212, 255];

    internal static void Verify()
    {
        var id = Guid.Parse("853c80ef-3c37-49fd-aa49-938b674adae6");
        var path = "/texture/" + new string('a', 64);
        var official = "textures.minecraft.net" + path;
        var url = PlayerHeadLookup.SkinUrl(Session("http://" + official, id, id), id);
        Check(url?.AbsoluteUri == "https://" + official, "An official legacy HTTP skin URL did not switch to HTTPS.");
        Check(PlayerHeadLookup.SkinUrl(Session("https://textures.minecraft.net.example.com" + path, id, id), id) is null &&
            PlayerHeadLookup.SkinUrl(Session("https://" + official, id, Guid.Empty), id) is null,
            "The player skin resolver accepted a different host or profile.");
        Check(PlayerHeadLookup.ReadFace([]) is null && PlayerHeadLookup.ReadFace(Skin(128, 128, false)) is null,
            "A broken or oversized skin layout was accepted.");
        Check(PlayerHeadLookup.ReadFace(Skin(64, 64, false)) is { IsFrozen: true, PixelWidth: 8, PixelHeight: 8 } face &&
            HasOverlay(face) && Pixel(face, 1, 0).SequenceEqual(Base), "The head crop did not compose the face and hat.");
        Check(PlayerHeadLookup.ReadFace(Skin(64, 32, true)) is { } legacy && Pixel(legacy, 0, 0).SequenceEqual(Base),
            "The opaque unused hat section covered a legacy skin.");
        Console.WriteLine("Official skin URL validation, image size, pixel crop and legacy transparency verified.");
    }

    internal static async Task VerifyLiveAsync(Storage storage)
    {
        using var lookup = new PlayerHeadLookup(storage);
        var request = lookup.GetAsync("jeb_");
        Check(ReferenceEquals(request, lookup.GetAsync("Jeb_")), "Both player lists started separate lookups for the same nickname.");
        Check(await request is { IsFrozen: true, PixelWidth: 8, PixelHeight: 8 }, "The official Minecraft head did not load.");
        Check(File.Exists(Path.Combine(storage.Data, "cache", "player-heads", "head-jeb_.png")), "The official skin was not cached.");
        Console.WriteLine("The official Minecraft profile returned a rendered, cached player head.");
    }

    internal static void Cache(Storage storage, string name)
    {
        var dir = Directory.CreateDirectory(Path.Combine(storage.Data, "cache", "player-heads")).FullName;
        File.WriteAllBytes(Path.Combine(dir, "head-" + name.ToLowerInvariant() + ".png"), Skin(64, 64, false));
    }

    internal static bool HasOverlay(BitmapSource image) => Pixel(image, 0, 0).SequenceEqual(Overlay);

    static byte[] Pixel(BitmapSource bitmap, int x, int y)
    {
        var bytes = new byte[4];
        bitmap.CopyPixels(new Int32Rect(x, y, 1, 1), bytes, 4, 0);
        return bytes;
    }

    static byte[] Skin(int width, int height, bool opaqueHat)
    {
        using var bitmap = new SKBitmap(width, height);
        bitmap.Erase(SKColors.Transparent);
        using var canvas = new SKCanvas(bitmap);
        using var solid = new SKPaint { Color = new(119, 82, 51) };
        canvas.DrawRect(8, 8, 8, 8, solid);
        solid.Color = new(212, 118, 33);
        canvas.DrawRect(40, 8, opaqueHat ? 8 : 1, opaqueHat ? 8 : 1, solid);
        canvas.Flush();
        using var png = bitmap.Encode(SKEncodedImageFormat.Png, 100);
        return png.ToArray();
    }

    static string Session(string url, Guid id, Guid textureId)
    {
        var payload = JsonSerializer.Serialize(new { profileId = textureId.ToString("N"), textures = new { SKIN = new { url } } });
        var properties = new[] { new { name = "textures", value = Convert.ToBase64String(Encoding.UTF8.GetBytes(payload)) } };
        return JsonSerializer.Serialize(new { id = id.ToString("N"), properties });
    }

    static void Check(bool success, string message)
    {
        if (!success) throw new InvalidOperationException(message);
    }
}

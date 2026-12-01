using System.Windows;
using System.Windows.Controls;

namespace WitherServerManager;

public partial class ServerSetupForm : UserControl
{
    internal ServerSetupForm(Server server, PackInfo pack)
    {
        InitializeComponent();
        ServerNameInput.Text = server.Name;
        var minecraft = pack.Minecraft.Length > 0 ? $"Minecraft {pack.Minecraft}" : "";
        var loader = $"{pack.Loader} {pack.LoaderVersion}".Trim();
        PackTitle.Text = (minecraft.Length, loader.Length) switch
        {
            (0, 0) => pack.Description,
            (0, _) => loader,
            (_, 0) => minecraft,
            _ => $"{minecraft} · {loader}"
        };
        if (pack.Java > 0)
        {
            RuntimeHint.Text = $"Java {pack.Java} · автоматически";
            RuntimeHint.Visibility = Visibility.Visible;
        }
    }
}

using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Threading;

namespace WitherSetup;

internal partial class ForceUpdateConfirmation : Window
{
    internal ForceUpdateConfirmation(bool force = true)
    {
        InitializeComponent();
        SetupMotion.Attach(this);
        if (!force)
        {
            Title = Heading.Text = "Закрыть Wither и обновить?";
            Explanation.Text = "После подтверждения установщик безопасно закроет запущенный Wither и заменит файлы программы. Если лаунчер не ответит, обновление остановится. Отмена оставит Wither открытым.";
            ConfirmButton.Content = "Закрыть и обновить";
        }
        FocusManager.SetFocusedElement(this, CancelButton);
    }

    protected override void OnContentRendered(EventArgs e)
    {
        base.OnContentRendered(e);
        CancelButton.Focus();
    }

    protected override void OnPreviewKeyDown(KeyEventArgs e)
    {
        if (e.Key == Key.Escape)
        {
            e.Handled = true;
            DialogResult = false;
            return;
        }
        base.OnPreviewKeyDown(e);
    }

    void DragTitle(object sender, MouseButtonEventArgs e)
    {
        if(e.ButtonState == MouseButtonState.Pressed)
        {
            try { DragMove(); }
            catch(InvalidOperationException) { }
        }
    }

    void CancelClick(object sender, RoutedEventArgs e) => DialogResult = false;

    void ConfirmClick(object sender, RoutedEventArgs e) => DialogResult = true;

    internal static void Verify()
    {
        static void Check(bool allowed, string message)
        {
            if (!allowed) throw new InvalidOperationException(message);
        }

        bool? Run(Action<ForceUpdateConfirmation> action, bool force = true)
        {
            var dialog = new ForceUpdateConfirmation(force)
            {
                WindowStartupLocation = WindowStartupLocation.Manual, Left = -16000, Top = -16000,
                Opacity = 0, ShowActivated = false
            };
            Check(dialog.CancelButton.IsDefault && dialog.CancelButton.IsCancel && !dialog.ConfirmButton.IsDefault &&
                ReferenceEquals(FocusManager.GetFocusedElement(dialog), dialog.CancelButton),
                "Forced update does not default to the safe action.");
            Exception? error = null;
            dialog.ContentRendered += (_, _) => dialog.Dispatcher.BeginInvoke(DispatcherPriority.Input, () =>
            {
                try {
                    if(Environment.GetEnvironmentVariable("WITHER_WPF_SETUP_CAPTURE_DIR") is {Length:>0} folder &&
                       dialog.Content is System.Windows.Media.Visual visual)
                    {
                        System.IO.Directory.CreateDirectory(folder);
                        var width=(int)Math.Ceiling(dialog.ActualWidth);
                        var height=(int)Math.Ceiling(dialog.ActualHeight);
                        var bitmap=new System.Windows.Media.Imaging.RenderTargetBitmap(width,height,96,96,System.Windows.Media.PixelFormats.Pbgra32);
                        bitmap.Render(visual);
                        var encoder=new System.Windows.Media.Imaging.PngBitmapEncoder();
                        encoder.Frames.Add(System.Windows.Media.Imaging.BitmapFrame.Create(bitmap));
                        using(var output=System.IO.File.Create(System.IO.Path.Combine(folder,force?"force-update.png":"close-and-update.png"))) encoder.Save(output);
                    }
                    action(dialog);
                }
                catch (Exception ex) { error = ex; dialog.Close(); }
            });
            var result = dialog.ShowDialog();
            if (error is not null) throw new InvalidOperationException("Forced-update dialog action failed.", error);
            return result;
        }

        static void Click(Button button) => button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent, button));
        Check(Run(dialog => Click(dialog.CancelButton)) != true, "Cancel confirmed a forced update.");
        Check(Run(dialog => Click(dialog.CloseButton)) != true, "Close confirmed a forced update.");
        Check(Run(dialog => dialog.Close()) != true, "Closing the window confirmed a forced update.");
        Check(Run(dialog =>
        {
            var source = PresentationSource.FromVisual(dialog) ?? throw new InvalidOperationException("Dialog has no native presentation source.");
            dialog.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice, source, Environment.TickCount, Key.Escape)
            { RoutedEvent = Keyboard.PreviewKeyDownEvent });
        }) != true, "Escape confirmed a forced update.");
        Check(Run(dialog => Click(dialog.ConfirmButton)) == true, "Confirm did not accept the forced update.");
        Check(Run(dialog => Click(dialog.CancelButton), false) != true, "Cancel accepted a normal update.");
        Check(Run(dialog => Click(dialog.ConfirmButton), false) == true, "Confirm did not accept a normal update.");
    }
}

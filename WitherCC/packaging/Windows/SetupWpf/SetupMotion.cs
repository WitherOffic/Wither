using System.Runtime.CompilerServices;
using System.Windows;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Media3D;

namespace WitherSetup;

internal static class SetupMotion
{
    internal static bool Enabled(Window window) =>
        SystemParameters.ClientAreaAnimation && !SystemParameters.HighContrast && window.IsLoaded && window.Opacity > 0;
    static DoubleAnimation Ease(double from, double to, int milliseconds) =>
        new(from,to,TimeSpan.FromMilliseconds(milliseconds)) {
            EasingFunction=new QuadraticEase{EasingMode=EasingMode.EaseOut},FillBehavior=FillBehavior.Stop
        };

    internal static void Reveal(FrameworkElement surface, Window window, double start=.82, int time=150)
    {
        if(Enabled(window)) surface.BeginAnimation(UIElement.OpacityProperty,Ease(start,1,time),HandoffBehavior.SnapshotAndReplace);
    }

    static ButtonBase? ButtonFrom(object? source)
    {
        for(var item=source as DependencyObject;item is not null;)
        {
            if(item is ButtonBase button) return button;
            item=item is Visual or Visual3D ? VisualTreeHelper.GetParent(item) : LogicalTreeHelper.GetParent(item);
        }
        return null;
    }

    internal static void Attach(Window window)
    {
        ButtonBase? hovered=null, down=null;
        var transforms=new ConditionalWeakTable<ButtonBase,ScaleTransform>();
        void Hover(ButtonBase button, bool enter)
        {
            if(!Enabled(window) || button.Template?.FindName("Hover",button) is not UIElement glow) return;
            glow.BeginAnimation(UIElement.OpacityProperty, Ease(enter ? 0 : .42,enter ? .42 : 0,enter ? 125 : 105),
                HandoffBehavior.SnapshotAndReplace);
        }
        void Scale(ButtonBase button, bool press)
        {
            if(!Enabled(window)) return;
            // Keep the button's layout/hit policy intact; only its rendered highlight moves.
            var transform=transforms.GetValue(button, b=>{
                var value=new ScaleTransform(1,1);
                b.RenderTransformOrigin=new Point(.5,.5);
                b.RenderTransform=value;
                return value;
            });
            var from=transform.ScaleX;
            if(press) { transform.ScaleX=.978; transform.ScaleY=.978; }
            else { transform.ScaleX=1; transform.ScaleY=1; }
            transform.BeginAnimation(ScaleTransform.ScaleXProperty,Ease(from,press ? .978 : 1,press ? 70 : 115),HandoffBehavior.SnapshotAndReplace);
            transform.BeginAnimation(ScaleTransform.ScaleYProperty,Ease(from,press ? .978 : 1,press ? 70 : 115),HandoffBehavior.SnapshotAndReplace);
        }
        void Release()
        {
            if(down is not { } last) return;
            down=null;
            Scale(last,false);
        }
        window.Loaded+=(_,_)=>{if(window.Content is FrameworkElement content) Reveal(content,window);};
        window.AddHandler(UIElement.PreviewMouseMoveEvent,new MouseEventHandler((_,e)=>{
            var next=ButtonFrom(e.OriginalSource);
            if(next is { IsEnabled:false }) next=null;
            if(next==hovered)return;
            if(hovered is { } old) Hover(old,false);
            hovered=next;
            if(next is not null) Hover(next,true);
        }),true);
        window.AddHandler(Mouse.PreviewMouseDownEvent,new MouseButtonEventHandler((_,e)=>{
            if(e.ChangedButton!=MouseButton.Left) return;
            Release();
            down=ButtonFrom(e.OriginalSource);
            if(down is { IsEnabled:true }) Scale(down,true);
        }),true);
        window.AddHandler(Mouse.PreviewMouseUpEvent,new MouseButtonEventHandler((_,e)=>{if(e.ChangedButton==MouseButton.Left) Release();}),true);
        window.LostMouseCapture+=(_,_)=>Release();
        window.Deactivated+=(_,_)=>Release();
        window.MouseLeave+=(_,_)=>{
            if(hovered is { } old) Hover(old,false);
            hovered=null;
            Release();
        };
    }
}

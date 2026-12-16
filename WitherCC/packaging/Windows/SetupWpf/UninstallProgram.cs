using System;
using System.IO;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Collections.Generic;
using System.Reflection;
using System.Threading;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.RegularExpressions;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("Удаление Wither")]
[assembly: AssemblyProduct("Wither")]
[assembly: AssemblyCompany("WitherOffic")]
namespace WitherMaintenance
{
    static class Uninstall
    {
        const string Key = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\Wither";
        const string Receipt = ".wither-install-v1";
        const string MainExe = "Wither.exe";
        const string Name = "WitherUninstall.exe";

        [STAThread]
        static int Main(string[] args)
        {

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            if (args.Length == 1 && args[0] == "--preview-uninstall") return Preview(false);
            if (args.Length == 1 && args[0] == "--preview-uninstall-danger") return Preview(true);
            if (args.Length == 2 && args[0] == "--preview-layout-test") return PreviewLayoutTest(args[1]);
            if (args.Length == 3 && args[0] == "--close-fixture" && args[1].Length == 32)
                return CloseFixture(args[1], args[2]);
            try
            {
                return args.Length == 1 && args[0] == "--self-test" ? SelfTest() : Run(args);
            }
            catch (Exception e)
            {
                if (args.Length == 1 && args[0] == "--self-test") return 1;
                Dialog("ОПЕРАЦИЯ ПРЕРВАНА", "Не удалось удалить Wither", e.Message, "Понятно", null, false);
                return 1;
            }
        }

        static int Run(string[] args)
        {
            string target, id, registeredVersion;
            using (var reg = Registry.CurrentUser.OpenSubKey(Key))
            {
                if (reg == null) return 2;
                target = reg.GetValue("InstallLocation") as string;
                id = reg.GetValue("WitherId") as string;
                registeredVersion = reg.GetValue("DisplayVersion") as string;
            }
            Guid identity;
            if (string.IsNullOrWhiteSpace(target) || !Guid.TryParseExact(id, "N", out identity) ||
                target.StartsWith(@"\\", StringComparison.Ordinal) || !Path.IsPathRooted(target))
                throw new IOException("Windows не подтвердила расположение Wither.");
            string registeredTarget = target;
            target = Path.GetFullPath(target).TrimEnd(Path.DirectorySeparatorChar);
            string marker = Path.Combine(target, Receipt), exe = Path.Combine(target, MainExe), original = Path.Combine(target, Name);
            foreach (string p in new[] { marker, exe, original }) RejectLinks(p);
            ValidateReceipt(marker, id);
            string current = Path.GetFullPath(Assembly.GetExecutingAssembly().Location);
            if (args.Length == 0)
            {
                if (!Same(current, original)) return 2;
                var dataPaths = DataPaths(target, LocalWitherRoot());
                if (!ConfirmUninstall(string.Join("\n", dataPaths))) return 0;
                string temp = OutsideWorkingDirectory(target, dataPaths);
                Environment.CurrentDirectory = temp;
                if (!CloseLauncher(exe, id)) return 0;
                foreach (string dataPath in dataPaths) PlanManagedData(dataPath);
                AssertNotRunning(exe);
                string copy = Path.Combine(temp, "Wither-Uninstall-" + Guid.NewGuid().ToString("N") + ".exe");
                File.Copy(current, copy, false);
                string nonce = Guid.NewGuid().ToString("N");
                using (var ready = new EventWaitHandle(false, EventResetMode.ManualReset, @"Local\Wither.Uninstall.Ready." + nonce))
                {
                    var p = new ProcessStartInfo(copy, "--remove " + id + " " + Process.GetCurrentProcess().Id +
                        " purge " + nonce);
                    p.WorkingDirectory = temp;
                    p.UseShellExecute = false;
                    p.CreateNoWindow = true;
                    using (var child = Process.Start(p))
                        if (child == null || !ready.WaitOne(6000))
                            throw new IOException("Служебное окно удаления не подтвердило запуск. Ничего не удалено.");
                }
                return 0;
            }
            int pid;
            Guid readyId;
            if (args.Length != 5 || args[3] != "purge" || !Guid.TryParseExact(args[4], "N", out readyId) ||
                args[0] != "--remove" || args[1] != id || !int.TryParse(args[2], out pid) || pid <= 0 ||
                !Same(Path.GetDirectoryName(current), Path.GetTempPath().TrimEnd(Path.DirectorySeparatorChar)) ||
                !Path.GetFileName(current).StartsWith("Wither-Uninstall-", StringComparison.Ordinal)) return 2;
            // Require a live, verified parent. The nonce handshake gives the original time to be
            // observed before it exits and ensures a bare invocation cannot use the missing-PID path.
            try
            {
                using (var parent = Process.GetProcessById(pid))
                using (var ready = EventWaitHandle.OpenExisting(@"Local\Wither.Uninstall.Ready." + readyId.ToString("N")))
                {
                    if (parent.HasExited || !Same(parent.MainModule.FileName, original)) return 2;
                    ready.Set();
                    if (!parent.WaitForExit(8000)) return 2;
                }
            }
            catch (ArgumentException) { return 2; }
            catch (WaitHandleCannotBeOpenedException) { return 2; }
            Environment.CurrentDirectory = OutsideWorkingDirectory(target, DataPaths(target, LocalWitherRoot()));
            var quarantined = new List<KeyValuePair<string,string>>();
            // The updater and remover must not touch the same install concurrently.
            using (var transaction = new Mutex(false, @"Local\Wither.Setup." + Environment.UserName))
            {
                bool acquired;
                try { acquired = transaction.WaitOne(0); }
                catch (AbandonedMutexException) { acquired = true; }
                if (!acquired)
                    throw new IOException("Сейчас Wither устанавливается или обновляется. Повторите попытку после завершения.");
                try
                {
                    using (var launcher = OpenLifecycle())
                    {
                        bool idle;
                        try { idle = launcher.WaitOne(0); }
                        catch (AbandonedMutexException) { idle = true; }
                        if (!idle) throw new IOException("Закрой Wither через трей и повтори. Удаление не началось.");
                        try
                        {
                            using (var currentReg = Registry.CurrentUser.OpenSubKey(Key))
                            {
                                if (currentReg == null || !Same(currentReg.GetValue("InstallLocation") as string, registeredTarget) ||
                                    !Same(currentReg.GetValue("WitherId") as string, id) ||
                                    !Same(currentReg.GetValue("DisplayVersion") as string, registeredVersion))
                                    throw new IOException("Установка Wither изменилась. Запустите удаление заново.");
                            }
                            ValidateReceipt(marker, id);
                            AssertNotRunning(exe);
                            var localRoot = LocalWitherRoot();
                            string cache = Path.Combine(localRoot, "QtRuntime");
                            var cached = PlanQtCache(cache);
                            try
                            {
                                var paths = DataPaths(target, localRoot);
                                foreach (string path in paths) PlanManagedData(path);
                                foreach (string path in paths)
                                {
                                    string staged = StageManagedData(path);
                                    if (staged != null) quarantined.Add(new KeyValuePair<string,string>(path,staged));
                                }
                                RemoveInstalledProgram(target, exe, cache, cached);
                            }
                            catch (Exception ex)
                            {
                                for (int i=quarantined.Count-1;i>=0;i--)
                                {
                                    var entry = quarantined[i];
                                    try
                                    {
                                        RejectLinks(entry.Value);
                                        RejectLinks(entry.Key);
                                        Directory.Move(entry.Value, entry.Key);
                                        quarantined.RemoveAt(i);
                                    }
                                    catch (IOException) { }
                                    catch (UnauthorizedAccessException) { }
                                }
                                if (quarantined.Count>0)
                                {
                                    var saved = quarantined.ConvertAll(x => x.Value);
                                    throw new IOException(ex.Message + "\n\nДанные сохранены в этих папках:\n" + string.Join("\n", saved), ex);
                                }
                                throw;
                            }
                            foreach (var entry in quarantined)
                            {
                                try { DeleteStagedData(entry.Value); }
                                catch (Exception ex)
                                { throw new IOException("Приложение удалено, но Windows мешает удалить данные:\n" + entry.Value + "\n\n" + ex.Message, ex); }
                            }
                            if (!Same(target, localRoot)) DeleteEmptyOwnedFolder(localRoot);
                            RemoveProgramDirectory(target, marker, id, current);
                            Registry.CurrentUser.DeleteSubKey(Key, false);
                        }
                        finally { launcher.ReleaseMutex(); }
                    }
                }
                finally { transaction.ReleaseMutex(); }
            }
            MoveFileEx(current, null, 4); // Best-effort temporary stub cleanup at reboot.
            string outcome = "Приложение, ярлыки и локальные данные Wither удалены безвозвратно.";
            if (Directory.Exists(target))
                outcome += "\n\nПапка установки не пуста: неизвестные или ещё занятые файлы оставлены на месте.\n" + target;
            string remainingCache = Path.Combine(LocalWitherRoot(), "QtRuntime");
            if (Directory.Exists(remainingCache))
                outcome += "\n\nНеподтверждённые файлы в папке кеша оставлены без изменений.\n" + remainingCache;
            Dialog("ГОТОВО", "Wither удалён", outcome, "Закрыть", null, false);
            return 0;
        }


        static string OutsideWorkingDirectory(string target, List<string> dataPaths)
        {
            string temp = Path.GetFullPath(Path.GetTempPath());
            RejectLinks(temp);
            var forbidden = new List<string>(dataPaths) { target, LocalWitherRoot() };
            foreach (var root in forbidden)
            {
                string prefix = root.TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar;
                if (temp.TrimEnd(Path.DirectorySeparatorChar).Equals(root.TrimEnd(Path.DirectorySeparatorChar), StringComparison.OrdinalIgnoreCase) ||
                    temp.StartsWith(prefix, StringComparison.OrdinalIgnoreCase))
                    throw new IOException("Временная папка Windows находится в каталоге Wither. Удаление не начато.");
            }
            return temp;
        }

        static string LocalWitherRoot()
        {
            string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            if (string.IsNullOrEmpty(local) || !Path.IsPathRooted(local) || local.StartsWith(@"\\", StringComparison.Ordinal))
                throw new IOException("Не удалось подтвердить локальную папку Wither.");
            return Path.Combine(Path.GetFullPath(local), "Wither");
        }

        static List<string> DataPaths(string target,string localRoot)
        {
            var paths = new List<string>();
            foreach (string candidate in new[] {
                Path.Combine(localRoot,"data"), Path.Combine(localRoot,"WitherCCData"), Path.Combine(target,"WitherCCData") })
            {
                var path = Path.GetFullPath(candidate);
                if (!paths.Exists(p => Same(p,path))) paths.Add(path);
            }
            return paths;
        }

        static Mutex OpenLifecycle()
        {
            using (var user=WindowsIdentity.GetCurrent())
            using (var sha=SHA256.Create())
            {
                var sid=user.User==null?Environment.UserName:user.User.Value;
                var suffix=BitConverter.ToString(sha.ComputeHash(Encoding.UTF8.GetBytes(sid))).Replace("-","").Substring(0,24);
                return new Mutex(false,@"Local\Wither.Desktop."+suffix);
            }
        }

        static bool ConfirmUninstall(string data, Action<Form> fixture = null, float fixtureScale = 0)
        {
            return Dialog("ПОЛНОЕ УДАЛЕНИЕ • WITHER", "Удалить Wither полностью?",
                "Лаунчер закроется. Его сборки, миры, настройки и локальные резервные копии будут удалены безвозвратно.\n\n" +
                data + "\n\nДругие установки Minecraft, переносные копии и облачные данные не затрагиваются.",
                "Удалить Wither", null, true, fixture, fixtureScale) == DialogResult.OK;
        }

        static int Preview(bool dangerous)
        {
            ConfirmUninstall(@"C:\Users\Player\AppData\Local\Wither\data");
            return 0;
        }
        // Fixture renders the same modal presentation without invoking Run/registry/data.
        static int PreviewLayoutTest(string folder)
        {
            try
            {
                if (!Directory.Exists(folder)) return 4;
                foreach (float factor in new [] { 1f, 1.5f })
                foreach (bool danger in new [] { false, true })
                {
                    bool completed = false;
                    Action<Form> inspect = form =>
                    {
                        try
                        {
                            var cancel = form.Controls["Cancel"] as Button;
                            var remove = form.Controls["Primary"] as Button;
                            var more = form.Controls["Danger"] as Button;
                            var close = form.Controls["Close"] as Button;
                            if (cancel == null || remove == null || close == null || more != null ||
                                form.AcceptButton != cancel || form.CancelButton != cancel ||
                                cancel.TabIndex != 0 || !cancel.TabStop || !remove.TabStop || close.AccessibleName != "Закрыть" ||
                                form.ClientSize.Width < (int)(570 * factor) || cancel.Top != remove.Top ||
                                cancel.Right > remove.Left - 9 * factor || form.ClientSize.Height - remove.Bottom < 19 * factor ||
                                (more != null && (more.Text != "Удалить приложение и данные" || more.Top != remove.Top || more.Right > cancel.Left - 12 * factor ||
                                    TextRenderer.MeasureText(more.Text, more.Font).Width + 18 * factor > more.Width)) ||
                                TextRenderer.MeasureText(remove.Text, remove.Font).Width + 18 * factor > remove.Width)
                                return;
                            using (var bitmap = new Bitmap(form.Width, form.Height))
                            {
                                form.DrawToBitmap(bitmap, new Rectangle(0, 0, form.Width, form.Height));
                                foreach (var button in new[] { cancel, remove, more, close })
                                {
                                    if (button == null) continue;
                                    if (bitmap.GetPixel(button.Left,button.Top).ToArgb() != form.BackColor.ToArgb() ||
                                        bitmap.GetPixel(button.Right-1,button.Bottom-1).ToArgb() != form.BackColor.ToArgb())
                                        return;
                                }
                                string file = (danger ? "danger" : "confirm") + "-" + (int)(factor * 100) + ".png";
                                using (var stream = File.Open(Path.Combine(folder, file), FileMode.CreateNew))
                                    bitmap.Save(stream, System.Drawing.Imaging.ImageFormat.Png);
                            }
                            completed = true;
                        }
                        finally
                        {
                            form.DialogResult = DialogResult.Cancel;
                            form.Close();
                        }
                    };
                    if (danger) ConfirmUninstall(@"C:\Users\Player\AppData\Local\Wither\data", inspect, factor);
                    else ConfirmUninstall("", inspect, factor);
                    if (!completed) return danger ? 6 : 5;
                }
                return 0;
            }
            catch { return 7; }
        }

        static DialogResult Dialog(string eyebrow, string heading, string details, string primary, string secondary, bool cancel,
            Action<Form> fixture = null, float fixtureScale = 0)
        {
            Color canvas = Color.FromArgb(25, 20, 33), panel = Color.FromArgb(41, 31, 56);
            Color ink = Color.FromArgb(248, 242, 255), sub = Color.FromArgb(221, 207, 238);
            Color accent = Color.FromArgb(225, 195, 255), danger = Color.FromArgb(255, 190, 204);
            using (var form = new Form())
            using (var brand = Icon.ExtractAssociatedIcon(Assembly.GetExecutingAssembly().Location))
            using (var mark = brand == null ? null : brand.ToBitmap())
            {
                form.Text = "Удаление Wither";
                form.StartPosition = FormStartPosition.CenterScreen;
                form.FormBorderStyle = FormBorderStyle.None;
                form.AutoScaleMode = AutoScaleMode.None;
                form.BackColor = canvas;
                form.ForeColor = ink;
                form.Icon = brand;
                form.MaximizeBox = false;
                form.MinimizeBox = false;
                float scale = fixtureScale > 0 ? fixtureScale : WindowScale(form);
                Func<int,int> px = dip => (int)Math.Round(dip * scale);
                using (var body = new Font("Segoe UI", 14f * scale, FontStyle.Regular, GraphicsUnit.Pixel))
                using (var bold = new Font("Segoe UI Semibold", 14f * scale, FontStyle.Regular, GraphicsUnit.Pixel))
                using (var large = new Font("Segoe UI", 29f * scale, FontStyle.Bold, GraphicsUnit.Pixel))
                {
                    form.Font = body;
                    const TextFormatFlags textFlags = TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix;
                    const string dangerLabel = "Удалить приложение и данные";
                    int pad = px(24);
                    int dangerWidth = secondary == null ? 0 : Math.Max(px(176), TextRenderer.MeasureText(dangerLabel, bold).Width + px(26));
                    int primaryWidth = Math.Max(px(152), TextRenderer.MeasureText(primary, bold).Width + px(24));
                    int rowWidth = primaryWidth + (cancel ? px(110) : 0) + (dangerWidth == 0 ? 0 : dangerWidth + px(13));
                    int width = Math.Max(px(570), 2 * pad + rowWidth), content = width - 2 * pad;
                    int headerEnd = px(64), headingTop = headerEnd + px(22);
                    int headingHeight = Math.Max(px(40), TextRenderer.MeasureText(heading, large, new Size(content, 0), textFlags).Height + px(4));
                    int bodyTop = headingTop + headingHeight + px(8);
                    var normalized = details.Replace("\r\n", "\n").Replace("\n", "\r\n");
                    int bodyDesired = TextRenderer.MeasureText(normalized, body, new Size(content - px(8), 0), textFlags).Height + px(8);
                    int bodyHeight = Math.Min(px(196), Math.Max(px(38), bodyDesired));
                    int actionTop = bodyTop + bodyHeight + px(18);
                    form.ClientSize = new Size(width, actionTop + px(42 + 20));
                    form.Paint += (sender, e) =>
                    {
                        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
                        using (var frame = RoundedPath(new RectangleF(scale, scale, form.Width - 2 * scale, form.Height - 2 * scale), px(14)))
                        using (var stroke = new Pen(Color.FromArgb(81, 64, 101), scale))
                            e.Graphics.DrawPath(stroke, frame);
                    };
                    form.Load += delegate { ClipWindow(form, scale); };
                    form.Controls.Add(new PictureBox { Image = mark, SizeMode = PictureBoxSizeMode.Zoom,
                        Bounds = new Rectangle(pad, px(16), px(28), px(28)), TabStop = false });
                    form.Controls.Add(new Label { Text = "WITHER", Font = bold, ForeColor = ink,
                        Bounds = new Rectangle(pad + px(40), px(16), px(125), px(28)), TextAlign = ContentAlignment.MiddleLeft });
                    form.Controls.Add(new Label { Text = eyebrow.Replace(" • WITHER", ""), Font = bold, ForeColor = accent,
                        Bounds = new Rectangle(pad, headerEnd, content, px(20)), TextAlign = ContentAlignment.MiddleLeft });
                    form.Controls.Add(new Label { Text = heading, Font = large,
                        Bounds = new Rectangle(pad, headingTop, content, headingHeight), TextAlign = ContentAlignment.MiddleLeft });
                    form.Controls.Add(new TextBox { Name = "Description", Multiline = true, WordWrap = true, ReadOnly = true,
                        BorderStyle = BorderStyle.None, TabStop = false, AccessibleName = "Описание", Text = normalized,
                        ForeColor = sub, BackColor = canvas, Bounds = new Rectangle(pad, bodyTop, content, bodyHeight),
                        ScrollBars = bodyDesired > bodyHeight ? ScrollBars.Vertical : ScrollBars.None });

                    var close = MakeButton("Close", "", panel, ink, canvas, bold, DialogResult.Cancel, scale);
                    close.Subtle = true;
                    close.CloseGlyph = true;
                    close.AccessibleName = "Закрыть";
                    close.Bounds = new Rectangle(width - pad - px(32), px(14), px(32), px(32));
                    close.TabIndex = 3;
                    form.Controls.Add(close);

                    var remove = MakeButton("Primary", primary, cancel && secondary == null ? danger : accent,
                        canvas, canvas, bold, DialogResult.OK, scale);
                    int removeWidth = primaryWidth;
                    remove.Bounds = new Rectangle(width - pad - removeWidth, actionTop, removeWidth, px(42));
                    remove.TabIndex = 1;
                    form.Controls.Add(remove);

                    if (cancel)
                    {
                        var dismiss = MakeButton("Cancel", "Отмена", panel, ink, canvas, bold, DialogResult.Cancel, scale);
                        dismiss.Bounds = new Rectangle(remove.Left - px(110), actionTop, px(100), px(42));
                        dismiss.TabIndex = 0;
                        form.Controls.Add(dismiss);
                        form.CancelButton = dismiss;
                        form.AcceptButton = dismiss;
                        form.Shown += delegate { dismiss.Focus(); };
                    }
                    else
                    {
                        form.AcceptButton = remove;
                        form.CancelButton = close;
                        form.Shown += delegate { remove.Focus(); };
                    }
                    if (secondary != null)
                    {
                        var more = MakeButton("Danger", dangerLabel, Color.FromArgb(72, 39, 61), danger, canvas, bold, DialogResult.Yes, scale);
                        more.AccessibleName = secondary;
                        more.Bounds = new Rectangle(pad, actionTop, dangerWidth, px(42));
                        more.TabIndex = 2;
                        form.Controls.Add(more);
                    }
                    if (fixture != null) form.Shown += delegate { form.BeginInvoke(new MethodInvoker(delegate { fixture(form); })); };
                    return form.ShowDialog() == DialogResult.None ? DialogResult.Cancel : form.DialogResult;
                }
            }
        }

        static GraphicsPath RoundedPath(RectangleF bounds, float radius)
        {
            var path = new GraphicsPath();
            float diameter = Math.Min(radius * 2, Math.Min(bounds.Width, bounds.Height));
            if (diameter <= 0) { path.AddRectangle(bounds); return path; }
            path.AddArc(bounds.Left, bounds.Top, diameter, diameter, 180f, 90f);
            path.AddArc(bounds.Right - diameter, bounds.Top, diameter, diameter, 270f, 90f);
            path.AddArc(bounds.Right - diameter, bounds.Bottom - diameter, diameter, diameter, 0f, 90f);
            path.AddArc(bounds.Left, bounds.Bottom - diameter, diameter, diameter, 90f, 90f);
            path.CloseFigure();
            return path;
        }

        [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr window);
        static float WindowScale(Form form)
        {
            try
            {
                uint dpi = GetDpiForWindow(form.Handle);
                if (dpi > 0) return dpi / 96f;
            }
            catch (EntryPointNotFoundException) { }
            using (var graphics = form.CreateGraphics()) return graphics.DpiX / 96f;
        }

        static void ClipWindow(Form form, float scale)
        {
            if (form.Width < 2 || form.Height < 2) return;
            var old = form.Region;
            using (var shape = RoundedPath(new RectangleF(0, 0, form.Width, form.Height), 15f * scale))
                form.Region = new Region(shape);
            if (old != null) old.Dispose();
        }

        sealed class WitherButton : Button
        {
            readonly Color fill, canvas;
            readonly float scale;
            bool hover, pressed;
            internal bool Subtle { get; set; }
            internal bool CloseGlyph { get; set; }
            internal WitherButton(Color fill, Color canvas, float scale)
            {
                this.fill = fill;
                this.canvas = canvas;
                this.scale = scale;
                FlatStyle = FlatStyle.Flat;
                FlatAppearance.BorderSize = 0;
                SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
            }

            Color Tint(float amount)
            {
                int target = amount < 0 ? 0 : 255;
                amount = Math.Abs(amount);
                return Color.FromArgb((int)(fill.R + (target - fill.R) * amount),
                    (int)(fill.G + (target - fill.G) * amount), (int)(fill.B + (target - fill.B) * amount));
            }

            protected override void OnPaintBackground(PaintEventArgs e)
            {
                // Paint the surrounding canvas in the same pass as the rounded face.
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                var gfx = e.Graphics;
                gfx.SmoothingMode = SmoothingMode.AntiAlias;
                gfx.PixelOffsetMode = PixelOffsetMode.HighQuality;
                gfx.Clear(canvas);
                var b = new RectangleF(scale, scale, Width - 2 * scale, Height - 2 * scale);
                if (b.Width <= 0 || b.Height <= 0) return;
                Color surface = Subtle && !hover && !pressed && !Focused ? canvas :
                    pressed ? Tint(-.15f) : hover ? Tint(.10f) : fill;
                Color edge = Focused && ShowFocusCues ? Color.FromArgb(224, 187, 255) :
                    Subtle && !hover && !pressed ? surface : Color.FromArgb(99, 76, 128);
                using (var shape = RoundedPath(b, (Subtle ? 9f : 8f) * scale))
                using (var brush = new SolidBrush(surface))
                using (var pen = new Pen(edge, Focused && ShowFocusCues ? 1.8f * scale : scale))
                {
                    gfx.FillPath(brush, shape);
                    gfx.DrawPath(pen, shape);
                }
                if (CloseGlyph)
                {
                    float cx = Width * 0.5f, cy = Height * 0.5f, r = 4.25f * scale;
                    using (var line = new Pen(ForeColor, 1.45f * scale))
                    {
                        line.StartCap = LineCap.Round;
                        line.EndCap = LineCap.Round;
                        gfx.DrawLine(line, cx-r, cy-r, cx+r, cy+r);
                        gfx.DrawLine(line, cx-r, cy+r, cx+r, cy-r);
                    }
                    return;
                }
                var textBounds = Rectangle.Inflate(ClientRectangle, -(int)Math.Ceiling(9 * scale), 0);
                using (var format = new StringFormat(StringFormat.GenericTypographic))
                using (var text = new SolidBrush(Enabled ? ForeColor : SystemColors.GrayText))
                {
                    format.Alignment = StringAlignment.Center;
                    format.LineAlignment = StringAlignment.Center;
                    format.FormatFlags |= StringFormatFlags.NoWrap;
                    gfx.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
                    gfx.DrawString(Text, Font, text, textBounds, format);
                }
            }

            protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
            protected override void OnMouseLeave(EventArgs e) { hover = false; pressed = false; Invalidate(); base.OnMouseLeave(e); }
            protected override void OnMouseDown(MouseEventArgs e) { if (e.Button == MouseButtons.Left) { pressed = true; Invalidate(); } base.OnMouseDown(e); }
            protected override void OnMouseUp(MouseEventArgs e) { pressed = false; Invalidate(); base.OnMouseUp(e); }
            protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
            protected override void OnLostFocus(EventArgs e) { pressed = false; Invalidate(); base.OnLostFocus(e); }
        }

        static WitherButton MakeButton(string name, string text, Color fill, Color ink, Color canvas,
            Font font, DialogResult result, float scale)
        {
            return new WitherButton(fill, canvas, scale) { Name = name, Text = text, UseVisualStyleBackColor = false,
                ForeColor = ink, BackColor = canvas, Font = font, DialogResult = result,
                AccessibleRole = AccessibleRole.PushButton, TabStop = true, Margin = Padding.Empty };
        }

        static bool IsOwnedLauncher(Process process, string exe)
        {
            try { return !process.HasExited && Same(process.MainModule.FileName, exe); }
            catch (InvalidOperationException) { return false; }
            catch (System.ComponentModel.Win32Exception) { return false; }
        }

        static bool AnyOwnedLauncher(string exe)
        {
            bool found = false;
            foreach (var process in Process.GetProcessesByName("Wither"))
                using (process) if (IsOwnedLauncher(process, exe)) found = true;
            return found;
        }

        static bool CloseLauncher(string exe, string id, Func<bool> testForce = null, int gracefulMilliseconds = 3000)
        {
            if (!AnyOwnedLauncher(exe)) return true;
            // Explicit full-removal confirmation is required before this method is called.
            if (testForce == null && TrySignal(id, true))
                return WaitForLauncherExit(exe, 45000) || ReportLauncherBusy();
            // The installed 0.40.2 launcher only implements the ordinary close event.
            for (int attempt = 0; attempt < 2; attempt++)
            {
                if (!TryRequestExit(id))
                    foreach (var process in Process.GetProcessesByName("Wither"))
                        using (process)
                            if (IsOwnedLauncher(process, exe))
                                try { process.CloseMainWindow(); } catch (InvalidOperationException) { }
                if (WaitForLauncherExit(exe, gracefulMilliseconds)) return true;
            }
            if (testForce == null) return ReportLauncherBusy();
            if (!testForce()) return false;
            // Force is exercised only against an isolated manufactured fixture, never a real install.
            foreach (var process in Process.GetProcessesByName("Wither"))
            {
                using (process)
                {
                    if (!IsOwnedLauncher(process, exe)) continue;
                    try { process.Kill(); process.WaitForExit(3000); }
                    catch (InvalidOperationException) { }
                    catch (System.ComponentModel.Win32Exception) { }
                }
            }
            if (!WaitForLauncherExit(exe, 2500))
                throw new IOException("Windows не разрешила закрыть Wither. Закрой лаунчер через трей и повтори. Удаление не началось.");
            return true;
        }

        static bool ReportLauncherBusy()
        {
            Dialog("УДАЛЕНИЕ ПРИОСТАНОВЛЕНО", "Wither ещё открыт",
                "Wither не завершил работу. Закрой игру или сервер, если они ещё работают, и повтори. Удаление файлов не началось.",
                "Понятно", null, false);
            return false;
        }

        static bool TryRequestExit(string id) { return TrySignal(id, false); }

        static bool TrySignal(string id, bool full)
        {
            try
            {
                using (var signal = EventWaitHandle.OpenExisting((full ? @"Local\Wither.Setup.ForceClose." : @"Local\Wither.Setup.Close.") + id))
                    return signal.Set();
            }
            catch (WaitHandleCannotBeOpenedException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }

        static bool WaitForLauncherExit(string exe, int milliseconds)
        {
            var timeout = Stopwatch.StartNew();
            while (AnyOwnedLauncher(exe) && timeout.ElapsedMilliseconds < milliseconds)
                Thread.Sleep(125);
            return !AnyOwnedLauncher(exe);
        }

        static void PlanManagedData(string data)
        {
            RejectLinks(data);
            if (!Directory.Exists(data)) return;
            AssertNoBundledRuntime(data);
            var stack = new Stack<string>();
            stack.Push(data);
            while (stack.Count > 0)
            {
                var current = stack.Pop();
                RejectLinks(current);
                foreach (string entry in Directory.EnumerateFileSystemEntries(current))
                {
                    RejectLinks(entry);
                    var attrs = File.GetAttributes(entry);
                    if ((attrs & FileAttributes.Directory) != 0) { stack.Push(entry); continue; }
                    var name = Path.GetFileName(entry);
                    if (name.EndsWith(".lock", StringComparison.OrdinalIgnoreCase))
                    {
                        try { using (File.Open(entry, FileMode.Open, FileAccess.Read, FileShare.None)) { } }
                        catch (IOException) { throw new IOException("Wither, Minecraft или сервер всё ещё используют локальные данные. Закрой игру и останови серверы, затем повтори. Игровые данные не удалялись."); }
                    }
                }
            }
        }

        static void AssertNoBundledRuntime(string data)
        {
            foreach (string executable in new[] { "java", "javaw" })
                foreach (var process in Process.GetProcessesByName(executable))
                    using (process)
                    {
                        try
                        {
                            if (!process.HasExited && process.MainModule.FileName.StartsWith(data.TrimEnd(Path.DirectorySeparatorChar) +
                                    Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
                                throw new IOException("Minecraft или сервер Wither ещё работает. Останови его и повтори. Игровые данные не удалялись.");
                        }
                        catch (InvalidOperationException) { }
                        catch (System.ComponentModel.Win32Exception) { }
                    }
        }

        static string StageManagedData(string data)
        {
            PlanManagedData(data);
            if (!Directory.Exists(data)) return null;
            string staged = Path.Combine(Path.GetDirectoryName(data), ".wither-uninstall-data-" + Guid.NewGuid().ToString("N"));
            RejectLinks(staged);
            Directory.Move(data, staged);
            return staged;
        }

        static void DeleteStagedData(string staged)
        {
            // Validate every descendant before deletion and never use a recursive
            // deletion primitive that might traverse junctions or symlinks.
            PlanManagedData(staged);
            var traversal = new Stack<string>();
            var directories = new Stack<string>();
            traversal.Push(staged);
            while (traversal.Count > 0)
            {
                string current = traversal.Pop();
                RejectLinks(current);
                directories.Push(current);
                foreach (string entry in Directory.EnumerateFileSystemEntries(current))
                {
                    RejectLinks(entry);
                    var attributes = File.GetAttributes(entry);
                    if ((attributes & FileAttributes.Directory) != 0) traversal.Push(entry);
                    else
                    {
                        if ((attributes & FileAttributes.ReadOnly) != 0)
                            File.SetAttributes(entry, attributes & ~FileAttributes.ReadOnly);
                        RejectLinks(entry);
                        File.Delete(entry);
                    }
                }
            }
            while (directories.Count > 0)
            {
                var directory = directories.Pop();
                RejectLinks(directory);
                Directory.Delete(directory, false);
            }
        }

        const string RuntimeReceipt = ".wither-qt-preview";
        const string RuntimeIdentity = "Wither Qt preview runtime v1";
        const string CacheLock = ".wither-install.lock";

        static bool OwnedQtCache(string dir)
        {
            var name = Path.GetFileName(dir);
            if (!Regex.IsMatch(name, @"\A(?:[0-9]+\.[0-9]+\.[0-9]+-[0-9a-fA-F]{64}|\.wither-(?:previous|stage)-[0-9a-fA-F]{32})\z"))
                return false;
            if ((File.GetAttributes(dir) & FileAttributes.ReparsePoint) != 0) return false;
            var marker = Path.Combine(dir, RuntimeReceipt);
            var exe = Path.Combine(dir, "bin", MainExe);
            var core = Path.Combine(dir, "bin", "Qt6Core.dll");
            RejectLinks(dir);
            RejectLinks(marker);
            RejectLinks(exe);
            RejectLinks(core);
            return File.Exists(marker) && new FileInfo(marker).Length == RuntimeIdentity.Length &&
                File.ReadAllText(marker) == RuntimeIdentity && File.Exists(exe) && File.Exists(core);
        }

        static List<string> PlanQtCache(string cache)
        {
            var planned = new List<string>();
            RejectLinks(cache);
            if (!Directory.Exists(cache)) return planned;
            var lockPath = Path.Combine(cache, CacheLock);
            RejectLinks(lockPath);
            if (File.Exists(lockPath))
                using (File.Open(lockPath, FileMode.Open, FileAccess.Read, FileShare.None)) { }
            foreach (var dir in Directory.GetDirectories(cache))
            {
                if (!OwnedQtCache(dir)) continue;
                AssertNotRunning(Path.Combine(dir,"bin",MainExe));
                // No traversal through a redirected descendant. Check every file before changing
                // the installed executable so a running cached child or a corrupt cache can be retried.
                var scan = new Stack<string>();
                scan.Push(dir);
                while (scan.Count != 0)
                {
                    var current = scan.Pop();
                    RejectLinks(current);
                    foreach(var item in Directory.EnumerateFileSystemEntries(current))
                    {
                        RejectLinks(item);
                        if ((File.GetAttributes(item) & FileAttributes.Directory) != 0) scan.Push(item);
                        else using (File.Open(item, FileMode.Open, FileAccess.Read, FileShare.None)) { }
                    }
                }
                planned.Add(dir);
            }
            return planned;
        }

        static void RemoveQtCache(string cache,List<string> planned)
        {
            RejectLinks(cache);
            if (!Directory.Exists(cache)) return;
            foreach (var dir in planned)
            {
                if (!Same(Path.GetDirectoryName(dir),cache) || !Directory.Exists(dir) || !OwnedQtCache(dir))
                    throw new IOException("Содержимое кеша Wither изменилось. Повтори удаление.");
                AssertNotRunning(Path.Combine(dir,"bin",MainExe));
                DeleteStagedData(dir);
            }
            var lockPath = Path.Combine(cache, CacheLock);
            RejectLinks(lockPath);
            if (File.Exists(lockPath) && new FileInfo(lockPath).Length == 0)
            {
                using (File.Open(lockPath, FileMode.Open, FileAccess.Read, FileShare.None)) { }
                File.Delete(lockPath);
            }
            RejectLinks(cache);
            if (Directory.GetFileSystemEntries(cache).Length == 0)
                Directory.Delete(cache, false);
        }

        static void RemoveInstalledProgram(string target, string exe, string cache, List<string> cached)
        {
            AssertNotRunning(exe);
            // Verify that Windows actually permits deleting the binary before disturbing shortcuts
            // and registration. If this fails, the user can close the launcher and retry unchanged.
            RemoveMaintenanceFiles(target);
            RemoveLauncherBinary(target);
            RemoveQtCache(cache,cached);
            DeleteLink(Environment.SpecialFolder.Programs, exe);
            DeleteLink(Environment.SpecialFolder.DesktopDirectory, exe);
            using (var startup = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Run", true))
            {
                if (startup != null)
                {
                    foreach (string name in new[] { "Wither", "WithMineManager", "WitherServerManager" })
                    {
                        var command = startup.GetValue(name) as string;
                        if (command != null && (command.Equals(exe, StringComparison.OrdinalIgnoreCase) ||
                            command.StartsWith("\"" + exe + "\" ", StringComparison.OrdinalIgnoreCase) ||
                            command.Equals("\"" + exe + "\"", StringComparison.OrdinalIgnoreCase)))
                            startup.DeleteValue(name, false);
                    }
                }
            }
            const string protocol = @"Software\Classes\wither-offic";
            string expected = "\"" + exe + "\" --discord-link \"%1\"";
            bool ownsProtocol;
            using (var command = Registry.CurrentUser.OpenSubKey(protocol + @"\shell\open\command"))
                ownsProtocol = string.Equals(command == null ? null : command.GetValue(null) as string, expected, StringComparison.OrdinalIgnoreCase);
            if (ownsProtocol) Registry.CurrentUser.DeleteSubKeyTree(protocol, false);
        }

        static void RetryFileOperation(Action work)
        {
            for (int attempt = 0; ; attempt++)
            {
                try { work(); return; }
                catch (IOException ex)
                {
                    var error = ex.HResult & 0xFFFF;
                    if (attempt >= 7 || (error != 16 && error != 32 && error != 33)) throw;
                }
                catch (UnauthorizedAccessException)
                {
                    if (attempt >= 7) throw;
                }
                Thread.Sleep(150 * (attempt + 1));
            }
        }

        static void DeleteEmptyOwnedFolder(string folder)
        {
            RetryFileOperation(delegate
            {
                RejectLinks(folder);
                if (Directory.Exists(folder) && Directory.GetFileSystemEntries(folder).Length == 0)
                    Directory.Delete(folder, false);
            });
        }

        static void RemoveProgramDirectory(string target, string marker, string id, string copy)
        {
            ValidateReceipt(marker, id);
            string original = Path.Combine(target, Name);
            try
            {
                RetryFileOperation(delegate { RejectLinks(original); File.Delete(original); });
                RetryFileOperation(delegate { RejectLinks(marker); File.Delete(marker); });
                DeleteEmptyOwnedFolder(target);
            }
            catch
            {
                // Keep a retry possible while a foreign process holds the directory open.
                RejectLinks(marker);
                RejectLinks(original);
                if (Directory.Exists(target))
                {
                    if (!File.Exists(marker))
                    {
                        using (var stream = new FileStream(marker, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                        using (var text = new StreamWriter(stream, new UTF8Encoding(false)))
                            text.Write("Wither.Install.v1:" + id);
                    }
                    if (!File.Exists(original)) File.Copy(copy, original, false);
                }
                throw;
            }
        }
        static void ValidateReceipt(string marker, string id)
        {
            RejectLinks(marker);
            if (!File.Exists(marker) || new FileInfo(marker).Length != "Wither.Install.v1:".Length + 32 ||
                File.ReadAllText(marker) != "Wither.Install.v1:" + id)
                throw new IOException("Установку не удалось подтвердить. Ничего не удалено.");
        }

        static void RemoveLauncherBinary(string target)
        {
            foreach (string file in new[] { MainExe, Name, Receipt })
                RejectLinks(Path.Combine(target, file));
            RetryFileOperation(delegate { string path = Path.Combine(target, MainExe); RejectLinks(path); File.Delete(path); });
        }

        static void RemoveMaintenanceFiles(string target)
        {
            foreach (string file in new[] { Name, Receipt })
                RejectLinks(Path.Combine(target, file));
            for (int attempt = 0; attempt < 4; attempt++)
            {
                if (!DeleteOnlyOwnedUpdateLeftovers(target)) return;
                if (attempt < 3) Thread.Sleep(350);
            }
            throw new IOException("Windows удерживает файлы обновления Wither. Закрой обновление и повтори.");

        }

        static int SelfTest()
        {
            string temp = Path.GetFullPath(Path.GetTempPath());
            string name = "WitherMaintenanceFixture-" + Guid.NewGuid().ToString("N");
            string root = Path.Combine(temp, name);
            string program = Path.Combine(root, "program");
            string data = Path.Combine(root, "data");
            Directory.CreateDirectory(program);
            Directory.CreateDirectory(data);
            File.WriteAllText(Path.Combine(data, "world.dat"), "world");
            File.WriteAllText(Path.Combine(program, "notes.txt"), "preserve");
            foreach (string f in new[] { MainExe, Name, Receipt }) File.WriteAllText(Path.Combine(program, f), "test");
            using (var locked = File.Open(Path.Combine(program, MainExe), FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                bool blocked = false;
                try { RemoveLauncherBinary(program); }
                catch (IOException) { blocked = true; }
                if (!blocked || !File.Exists(Path.Combine(program, Name)) ||
                    !File.Exists(Path.Combine(program, Receipt))) return 1;
            }
            string owned = Path.Combine(program, ".wither-update-" + Guid.NewGuid().ToString("N"));
            string pending = Path.Combine(program, ".wither-update-" + Guid.NewGuid().ToString("N"));
            string foreign = Path.Combine(program, ".wither-update-" + Guid.NewGuid().ToString("N"));
            foreach (string dir in new[] { owned, pending, foreign })
            {
                Directory.CreateDirectory(dir);
                File.WriteAllText(Path.Combine(dir, "worker.exe"), "fixture");
                File.WriteAllText(Path.Combine(dir, "target.name"), dir == foreign ? "Other.exe" : MainExe);
                File.WriteAllText(Path.Combine(dir, "update.log"), "fixture");
            }
            RemoveLauncherBinary(program);
            using (var locked = File.Open(Path.Combine(pending, "worker.exe"), FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                bool blocked = false;
                try { RemoveMaintenanceFiles(program); }
                catch (IOException) { blocked = true; }
                if (!blocked || Directory.Exists(owned) ||
                    !File.Exists(Path.Combine(pending, "target.name")) ||
                    !File.Exists(Path.Combine(foreign, "worker.exe"))) return 1;
            }
            DeleteOnlyOwnedUpdateLeftovers(program);
            if (Directory.Exists(pending)) return 1;
            File.Delete(Path.Combine(foreign, "worker.exe"));
            File.Delete(Path.Combine(foreign, "target.name"));
            File.Delete(Path.Combine(foreign, "update.log"));
            Directory.Delete(foreign, false);
            if (File.Exists(Path.Combine(program, MainExe)) || !File.Exists(Path.Combine(program, Name)) ||
                !File.Exists(Path.Combine(program, Receipt)) ||
                File.ReadAllText(Path.Combine(data, "world.dat")) != "world" ||
                File.ReadAllText(Path.Combine(program, "notes.txt")) != "preserve") return 1;
            // Exercise busy worlds and full removal using only the fixture.
            string save = Path.Combine(data, "game", "instances", "fixture", "game", "saves", "world");
            Directory.CreateDirectory(save);
            string sessionLock = Path.Combine(save, "session.lock");
            File.WriteAllText(sessionLock, "fixture");
            string emptyStage = Path.Combine(program, ".wither-update-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(emptyStage);
            DeleteOnlyOwnedUpdateLeftovers(program);
            if (Directory.Exists(emptyStage)) return 1;
            using (var locked = File.Open(sessionLock, FileMode.Open, FileAccess.Read, FileShare.None))
            {
                bool blocked = false;
                try { StageManagedData(data); }
                catch (IOException) { blocked = true; }
                if (!blocked || !File.Exists(Path.Combine(data, "world.dat"))) return 1;
            }
            string staged = StageManagedData(data);
            if (staged == null || Directory.Exists(data) || !File.Exists(Path.Combine(staged, "world.dat"))) return 1;
            DeleteStagedData(staged);
            if (Directory.Exists(staged) || File.ReadAllText(Path.Combine(program, "notes.txt")) != "preserve") return 1;
            if (!SelfTestQtCache(root, program)) return 1;
            if (!SelfTestClose(root, program) || !SelfTestDirectoryRetry(root)) return 1;
            // Exercise the final install-tree cleanup while preserving unknown files.
            var receipt = Path.Combine(program, Receipt);
            var installId = Guid.NewGuid().ToString("N");
            File.WriteAllText(receipt, "Wither.Install.v1:" + installId);
            RemoveProgramDirectory(program, receipt, installId, Assembly.GetExecutingAssembly().Location);
            if (File.Exists(Path.Combine(program, Name)) || File.Exists(receipt) ||
                File.ReadAllText(Path.Combine(program, "notes.txt")) != "preserve") return 1;
            File.Delete(Path.Combine(program, "notes.txt"));
            DeleteEmptyOwnedFolder(program);
            if (Directory.Exists(program)) return 1;
            Directory.Delete(root, false);
            return 0;
        }

        static bool SelfTestQtCache(string root,string program)
        {
            var localRoot = Path.Combine(root,"LocalWither");
            var cache = Path.Combine(localRoot,"QtRuntime");
            var owned = Path.Combine(cache, "0.31.0-"+new string('a',64));
            var previous = Path.Combine(cache, ".wither-previous-"+Guid.NewGuid().ToString("N"));
            var foreign = Path.Combine(cache, "0.31.1-"+new string('b',64));
            var paths = DataPaths(program, localRoot);
            if (paths.Count != 3) return false;
            foreach(string path in paths)
            {
                Directory.CreateDirectory(path);
                File.WriteAllText(Path.Combine(path,"world.dat"),"preserve");
            }
            foreach(string path in new[] {owned,previous,foreign})
            {
                Directory.CreateDirectory(Path.Combine(path,"bin"));
                File.WriteAllText(Path.Combine(path,"bin",MainExe),"stand-in");
                File.WriteAllText(Path.Combine(path,"bin","Qt6Core.dll"),"stand-in");
                File.WriteAllText(Path.Combine(path,RuntimeReceipt),path==foreign?"foreign":RuntimeIdentity);
            }
            File.WriteAllText(Path.Combine(cache,CacheLock),"");
            var cacheFile = Path.Combine(owned,"bin","Qt6Core.dll");
            using (var locked = File.Open(cacheFile,FileMode.Open,FileAccess.Read,FileShare.None))
            {
                bool blocked=false;
                try { PlanQtCache(cache); }
                catch (IOException) { blocked=true; }
                if (!blocked || !File.Exists(cacheFile)) return false;
            }
            var plan = PlanQtCache(cache);
            if (plan.Count != 2 || !plan.Contains(owned) || !plan.Contains(previous)) return false;
            RemoveQtCache(cache,plan);
            if (Directory.Exists(owned) || Directory.Exists(previous) || !Directory.Exists(foreign) ||
                File.Exists(Path.Combine(cache,CacheLock))) return false;
            foreach(string path in paths)
                if (File.ReadAllText(Path.Combine(path,"world.dat"))!="preserve") return false;
            // Delete only the manufactured test folders after proving foreign folders were preserved.
            DeleteStagedData(foreign);
            RemoveQtCache(cache,PlanQtCache(cache));
            if (Directory.Exists(cache)) return false;
            foreach(string path in paths)
            {
                var stage=StageManagedData(path);
                if (stage==null || Directory.Exists(path) || !File.Exists(Path.Combine(stage,"world.dat"))) return false;
                DeleteStagedData(stage);
            }
            Directory.Delete(localRoot,false);
            return true;
        }

        static bool SelfTestClose(string root, string program)
        {
            string another = Path.Combine(root, "unrelated");
            Directory.CreateDirectory(another);
            string exact = Path.Combine(program, MainExe), decoyPath = Path.Combine(another, MainExe);
            string source = Assembly.GetExecutingAssembly().Location;
            File.Copy(source, exact);
            File.Copy(source, decoyPath);
            var id = Guid.NewGuid().ToString("N");
            var forceId = Guid.NewGuid().ToString("N");
            var decoyId = Guid.NewGuid().ToString("N");
            var fullId = Guid.NewGuid().ToString("N");
            // Pre-create readiness events so the child cannot finish signalling before we open them.
            using (var ready = FixtureReady(id))
            using (var forceReady = FixtureReady(forceId))
            using (var decoyReady = FixtureReady(decoyId))
            using (var fullReady = FixtureReady(fullId))
            using (var decoy = StartCloseFixture(decoyPath, decoyId, false))
            using (var graceful = StartCloseFixture(exact, id, true))
            {
                try
                {
                    if (!ready.WaitOne(6000) || !decoyReady.WaitOne(6000)) return false;
                    if (!CloseLauncher(exact, id, delegate { return false; }, 750) ||
                        !graceful.WaitForExit(2000) || decoy.HasExited) return false;
                    using (var full = StartCloseFixture(exact, fullId, "full"))
                    {
                        try
                        {
                            if (!fullReady.WaitOne(6000) || !CloseLauncher(exact, fullId) ||
                                !full.WaitForExit(2000) || decoy.HasExited) return false;
                        }
                        finally { StopFixture(full); }
                    }
                    using (var stubborn = StartCloseFixture(exact, forceId, false))
                    {
                        try
                        {
                            if (!forceReady.WaitOne(6000)) return false;
                            if (CloseLauncher(exact, forceId, delegate { return false; }, 120) || stubborn.HasExited) return false;
                            if (!CloseLauncher(exact, forceId, delegate { return true; }, 120) ||
                                !stubborn.WaitForExit(2000) || decoy.HasExited) return false;
                        }
                        finally { StopFixture(stubborn); }
                    }
                }
                finally
                {
                    StopFixture(graceful);
                    StopFixture(decoy);
                }
            }
            File.Delete(exact);
            File.Delete(decoyPath);
            Directory.Delete(another, false);
            return true;
        }

        static Process StartCloseFixture(string path, string id, bool graceful)
        { return StartCloseFixture(path, id, graceful ? "graceful" : "stubborn"); }

        static Process StartCloseFixture(string path, string id, string mode)
        {
            return Process.Start(new ProcessStartInfo(path, "--close-fixture " + id + " " + mode)
            { UseShellExecute = false, CreateNoWindow = true });
        }

        static EventWaitHandle FixtureReady(string id)
        { return new EventWaitHandle(false, EventResetMode.ManualReset, @"Local\Wither.Uninstall.FixtureReady." + id); }

        static int CloseFixture(string id, string mode)
        {
            using (var signal = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\Wither.Setup.Close." + id))
            using (var ready = FixtureReady(id))
            using (var force = mode == "full" ? new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\Wither.Setup.ForceClose." + id) : null)
            {
                ready.Set();
                if (force != null) force.WaitOne(20000);
                else if (mode == "graceful") signal.WaitOne(20000);
                else Thread.Sleep(20000);
                return 0;
            }
        }

        static bool SelfTestDirectoryRetry(string root)
        {
            string target = Path.Combine(root, "cwd-blocker");
            Directory.CreateDirectory(target);
            var id = Guid.NewGuid().ToString("N");
            using (var ready = FixtureReady(id))
            using (var other = Process.Start(new ProcessStartInfo(Assembly.GetExecutingAssembly().Location,
                "--close-fixture " + id + " graceful")
            { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = target }))
            {
                try
                {
                    if (!ready.WaitOne(6000)) return false;
                    bool blocked = false;
                    try { Directory.Delete(target, false); }
                    catch (IOException) { blocked = true; }
                    catch (UnauthorizedAccessException) { blocked = true; }
                    if (!blocked || !Directory.Exists(target)) return false;
                    using (var signal = EventWaitHandle.OpenExisting(@"Local\Wither.Setup.Close." + id))
                    {
                        var release = new Thread(delegate() { Thread.Sleep(500); signal.Set(); });
                        release.Start();
                        try { DeleteEmptyOwnedFolder(target); }
                        finally { release.Join(); }
                    }
                    return !Directory.Exists(target) && other.WaitForExit(2000);
                }
                finally { StopFixture(other); }
            }
        }

        static void StopFixture(Process process)
        {
            if (process != null && !process.HasExited)
            {
                process.Kill();
                process.WaitForExit(3000);
            }
        }
        static void AssertNotRunning(string exe)
        {
            if (!File.Exists(exe)) return;
            foreach (var p in Process.GetProcessesByName("Wither"))
            {
                using (p)
                {
                    try { if (!p.HasExited && Same(p.MainModule.FileName, exe)) throw new IOException("Закрой Wither через трей и повтори."); }
                    catch (InvalidOperationException) { }
                    catch (System.ComponentModel.Win32Exception) { }
                }
            }
        }

        static bool DeleteOnlyOwnedUpdateLeftovers(string target)
        {
            const string prefix = ".wither-update-";
            bool retry = false;
            foreach (var dir in Directory.GetDirectories(target, prefix + "*"))
            {
                var name = Path.GetFileName(dir);
                Guid id;
                if (name.Length != prefix.Length + 32 || !Guid.TryParseExact(name.Substring(prefix.Length), "N", out id) ||
                    (File.GetAttributes(dir) & FileAttributes.ReparsePoint) != 0) continue;
                var entries = Directory.GetFileSystemEntries(dir);
                if (entries.Length == 0)
                {
                    try { Directory.Delete(dir, false); } catch (IOException) { retry = true; }
                    catch (UnauthorizedAccessException) { retry = true; }
                    continue;
                }
                string proof = Path.Combine(dir, "target.name");
                if (!File.Exists(proof) || new FileInfo(proof).Length > 20 ||
                    (File.GetAttributes(proof) & FileAttributes.ReparsePoint) != 0 || !Same(File.ReadAllText(proof), MainExe)) continue;
                // An updater which is still exiting may own worker.exe. Do not remove any of its
                // other files until Windows releases its executable image.
                string worker = Path.Combine(dir, "worker.exe");
                if (File.Exists(worker))
                {
                    if ((File.GetAttributes(worker) & FileAttributes.ReparsePoint) != 0) continue;
                    try { using (File.Open(worker, FileMode.Open, FileAccess.Read, FileShare.None)) { } }
                    catch (IOException) { retry = true; continue; }
                    catch (UnauthorizedAccessException) { retry = true; continue; }
                    try { File.Delete(worker); }
                    catch (IOException) { retry = true; continue; }
                    catch (UnauthorizedAccessException) { retry = true; continue; }
                }
                foreach (string file in new[] { "incoming.exe", "previous.exe", "release.json", "update.log",
                    "apply", "abort", "worker.ready", "app.ready", "installed" })
                {
                    string p = Path.Combine(dir, file);
                    try { if (File.Exists(p) && (File.GetAttributes(p) & FileAttributes.ReparsePoint) == 0) File.Delete(p); }
                    catch (IOException) { retry = true; }
                    catch (UnauthorizedAccessException) { retry = true; }
                }
                try
                {
                    // Keep the ownership proof if a worker is still locked or there are foreign files.
                    var remaining = Directory.GetFileSystemEntries(dir);
                    if (remaining.Length == 1 && Same(remaining[0], proof))
                    {
                        File.Delete(proof);
                        Directory.Delete(dir, false);
                    }
                }
                catch (IOException) { retry = true; }
                catch (UnauthorizedAccessException) { retry = true; }
            }
            return retry;
        }

        static void DeleteLink(Environment.SpecialFolder folder, string exe)
        {
            string dir = Environment.GetFolderPath(folder);
            if (string.IsNullOrEmpty(dir)) return;
            string file = Path.Combine(dir, "Wither.lnk");
            if (!File.Exists(file) || (File.GetAttributes(file) & FileAttributes.ReparsePoint) != 0) return;
            object shell = null, link = null;
            try
            {
                shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
                link = shell.GetType().InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { file });
                string value = link.GetType().InvokeMember("TargetPath", BindingFlags.GetProperty, null, link, null) as string;
                if (Same(value, exe)) File.Delete(file);
            }
            finally
            {
                if (link != null) Marshal.FinalReleaseComObject(link);
                if (shell != null) Marshal.FinalReleaseComObject(shell);
            }
        }

        static bool Same(string a, string b) { return string.Equals(a, b, StringComparison.OrdinalIgnoreCase); }
        static void RejectLinks(string path)
        {
            for (string p = path; p != null; p = Path.GetDirectoryName(p))
            {
                try { if ((File.GetAttributes(p) & FileAttributes.ReparsePoint) != 0) throw new IOException("Путь содержит ссылку."); }
                catch (FileNotFoundException) { }
                catch (DirectoryNotFoundException) { }
            }
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern bool MoveFileEx(string from, string to, int flags);
    }
}

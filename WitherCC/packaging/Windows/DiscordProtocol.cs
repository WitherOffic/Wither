using System;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32;

internal static class DiscordProtocol
{
    internal const string Path = @"Software\Classes\wither-offic";
    const string CommandPath = @"shell\open\command";
    const string Prior = "WitherQtPreviousWpf";
    const string Label = "URL:Wither";

    internal static string Invocation(string exe)
    {
        if (!System.IO.Path.IsPathRooted(exe) || exe.IndexOfAny(new[] {'"', '\r', '\n'}) >= 0)
            throw new ArgumentException("Expected a complete launcher path.", "exe");
        return "\"" + exe + "\" --discord-link \"%1\"";
    }

    // Only the known WPF install and our own handler may be replaced.
    internal static bool Register(RegistryKey hive, string path, string executable, string legacyExecutable)
    {
        if (!File.Exists(executable)) throw new FileNotFoundException("Wither is not installed.", executable);
        string target = Invocation(executable);
        string legacy = Invocation(legacyExecutable);
        using (var root = hive.CreateSubKey(path))
        using (var command = root.CreateSubKey(CommandPath)) {
            using (var dde = root.OpenSubKey(@"shell\open\ddeexec"))
                if (dde != null || command.GetValue("DelegateExecute", null) != null) return false;
            var current = new SavedValue(command, "");
            if (current.Data != null &&
                (current.Kind != RegistryValueKind.String || (!Matches(current.Data, target) && !Matches(current.Data, legacy))))
                return false;
            if (Matches(current.Data, target) && (root.GetValue("URL Protocol", null) as string) == "")
                return true;
            var caption = new SavedValue(root, "");
            var scheme = new SavedValue(root, "URL Protocol");
            var previous = new SavedValue(root, Prior);
            try {
                root.SetValue("", Label, RegistryValueKind.String);
                root.SetValue("URL Protocol", "", RegistryValueKind.String);
                if (Matches(current.Data, legacy)) root.SetValue(Prior, legacy, RegistryValueKind.String);
                else if (current.Data == null) root.DeleteValue(Prior, false);
                command.SetValue("", target, RegistryValueKind.String); // publish last
            } catch {
                current.Restore();
                previous.Restore();
                scheme.Restore();
                caption.Restore();
                throw;
            }
        }
        NotifyShell(path);
        return true;
    }

    internal static void Unregister(RegistryKey hive, string path, string executable, string legacyExecutable)
    {
        using (var root = hive.OpenSubKey(path, true)) {
            if (root == null) return;
            using (var command = root.OpenSubKey(CommandPath, true)) {
                if (command == null || !Matches(command.GetValue("", null, RegistryValueOptions.DoNotExpandEnvironmentNames), Invocation(executable)) ||
                    command.GetValueKind("") != RegistryValueKind.String) return;
                string legacy = Invocation(legacyExecutable);
                if (Matches(root.GetValue(Prior, null, RegistryValueOptions.DoNotExpandEnvironmentNames), legacy) && File.Exists(legacyExecutable))
                    command.SetValue("", legacy, RegistryValueKind.String);
                else {
                    command.DeleteValue("", false);
                    if (Matches(root.GetValue("", null), Label)) root.DeleteValue("", false);
                    if ((root.GetValue("URL Protocol", null) as string) == "") root.DeleteValue("URL Protocol", false);
                }
                root.DeleteValue(Prior, false);
            }
            RemoveEmpty(root, CommandPath);
            RemoveEmpty(root, @"shell\open");
            RemoveEmpty(root, "shell");
        }
        RemoveEmpty(hive, path);
        NotifyShell(path);
    }

    static bool Matches(object value, string expected) {
        return string.Equals(value as string, expected, StringComparison.OrdinalIgnoreCase);
    }
    static void RemoveEmpty(RegistryKey parent, string path) {
        bool empty;
        using (var key = parent.OpenSubKey(path)) empty = key != null && key.SubKeyCount == 0 && key.ValueCount == 0;
        if (empty) parent.DeleteSubKey(path, false);
    }
    static void NotifyShell(string path) {
        if (string.Equals(path, Path, StringComparison.OrdinalIgnoreCase))
            SHChangeNotify(0x08000000, 0, IntPtr.Zero, IntPtr.Zero);
    }
    [DllImport("shell32.dll")]
    static extern void SHChangeNotify(int eventId, uint flags, IntPtr a, IntPtr b);

    sealed class SavedValue {
        readonly RegistryKey key;
        readonly string name;
        internal readonly object Data;
        internal readonly RegistryValueKind Kind;
        internal SavedValue(RegistryKey key, string name) {
            this.key = key; this.name = name;
            Data = key.GetValue(name, null, RegistryValueOptions.DoNotExpandEnvironmentNames);
            Kind = Data == null ? RegistryValueKind.Unknown : key.GetValueKind(name);
        }
        internal void Restore() {
            if (Data == null) key.DeleteValue(name, false);
            else key.SetValue(name, Data, Kind);
        }
    }

    internal static void SelfTest(string root, string executable)
    {
        string path = @"Software\WitherPreviewTests\" + Guid.NewGuid().ToString("N");
        string legacy = System.IO.Path.Combine(root, "Legacy WPF.exe");
        string other = Invocation(System.IO.Path.Combine(root, "Other App.exe"));
        string target = Invocation(executable);
        var hive = Registry.CurrentUser;
        Func<string> Read = delegate { using (var key = hive.OpenSubKey(path + "\\" + CommandPath)) return key == null ? null : key.GetValue("", null) as string; };
        Action<string> Set = delegate(string value) { using (var key = hive.CreateSubKey(path + "\\" + CommandPath)) key.SetValue("", value, RegistryValueKind.String); };
        try {
            Require(Register(hive, path, executable, legacy) && Read() == target, "fresh registration");
            Require(Register(hive, path, executable, legacy) && Read() == target, "same target on upgrade");
            using (var key = hive.OpenSubKey(path, true)) key.SetValue("OtherValue", "preserve");
            Unregister(hive, path, executable, legacy);
            using (var key = hive.OpenSubKey(path)) Require(Read() == null && (string)key.GetValue("OtherValue") == "preserve", "remove fresh while preserving other values");

            File.WriteAllText(legacy, "test marker");
            Set(Invocation(legacy));
            Require(Register(hive, path, executable, legacy) && Read() == target, "WPF takeover");
            Require(Register(hive, path, executable, legacy), "idempotent WPF takeover");
            Unregister(hive, path, executable, legacy);
            Require(Read() == Invocation(legacy), "restore WPF on uninstall");

            Require(Register(hive, path, executable, legacy), "second takeover");
            File.Delete(legacy);
            Unregister(hive, path, executable, legacy);
            Require(Read() == null, "removed WPF not resurrected");
            Set(other);
            Require(!Register(hive, path, executable, legacy) && Read() == other, "do not replace unrelated handler");
            Unregister(hive, path, executable, legacy);
            Require(Read() == other, "do not remove unrelated handler");
            using (var key = hive.OpenSubKey(path + "\\" + CommandPath, true)) {
                key.DeleteValue("", false);
                key.SetValue("DelegateExecute", "{00000000-0000-0000-0000-000000000001}");
            }
            Require(!Register(hive, path, executable, legacy) && Read() == null, "do not replace delegated handler");
        } finally { hive.DeleteSubKeyTree(path, false); }

    }

    static void Require(bool good, string description) {
        if (!good) throw new InvalidOperationException("Discord protocol test failed: " + description);
    }
}

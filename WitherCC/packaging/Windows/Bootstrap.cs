using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("Wither")]
[assembly: AssemblyProduct("Wither")]
[assembly: AssemblyDescription("Wither")]
[assembly: AssemblyCompany("Wither")]

internal static partial class Bootstrap
{
    const string Marker = ".wither-qt-preview";
    const string Identity = "Wither Qt preview runtime v1";
    const string RegistryKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\WitherQtPreview";
    static string Version { get { return Assembly.GetExecutingAssembly().GetName().Version.ToString(3); } }
    static string InstallRoot { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", "WitherPreview"); } }
    static string LegacyExecutable { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", "Wither", "Wither.exe"); } }
    static string MenuRoot { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), "Wither Preview"); } }
    static string Executable(string runtime) { return Path.Combine(runtime, "bin", "Wither.exe"); }
    static string Temp() { return Path.Combine(Path.GetTempPath(), "WitherPreview-" + Guid.NewGuid().ToString("N")); }
    static string Quote(string value) { return "\"" + value + "\""; }

    [STAThread]
    static int Main(string[] args)
    {
        // Match the Windows manifests: packaged Qt paths can exceed MAX_PATH.
        AppContext.SetSwitch("Switch.System.IO.UseLegacyPathHandling",false);
        AppContext.SetSwitch("Switch.System.IO.BlockLongPaths",false);
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        try {
            if (args.Length == 1 && args[0] == "--self-test") return SelfTest();
            if (args.Length == 1 && args[0] == "--verify-bundle") { Verify(); return 0; }
#if UNINSTALL
            if (args.Length == 2 && args[0] == "--remove-confirmed") {
                int pid; if (!int.TryParse(args[1], out pid) || pid <= 0) return 7;
                try { using (var parent = Process.GetProcessById(pid)) if (!parent.WaitForExit(8000)) return 8; }
                catch (ArgumentException) { }
                if (!Directory.Exists(InstallRoot)) return 0;
                using (OpenLifecycle()) {
                var app = Path.Combine(InstallRoot,"app");
                RefuseRunning(app);
                if (!OwnedRuntime(app)) throw new IOException("Папка не принадлежит этой версии Wither.");
                DeleteOwnedRuntime(app);
                DiscordProtocol.Unregister(Registry.CurrentUser,DiscordProtocol.Path,Executable(app),LegacyExecutable);
                var uninstaller = Path.Combine(InstallRoot,"WitherUninstall.exe");
                if (File.Exists(uninstaller)) File.Delete(uninstaller);
                var lockPath = Path.Combine(InstallRoot,".wither-install.lock");
                AssertNoLinks(lockPath);
                if (File.Exists(lockPath)) File.Delete(lockPath);
                if (Directory.GetFileSystemEntries(InstallRoot).Length == 0) Directory.Delete(InstallRoot);
                var shortcut = Path.Combine(MenuRoot,"Wither.lnk");
                AssertNoLinks(MenuRoot);
                if (File.Exists(shortcut)) File.Delete(shortcut);
                if (Directory.Exists(MenuRoot) && Directory.GetFileSystemEntries(MenuRoot).Length == 0) Directory.Delete(MenuRoot);
                Registry.CurrentUser.DeleteSubKeyTree(RegistryKey, false);
                }
                MessageBox.Show("Приложение удалено. Сборки, миры и настройки сохранены.", "Wither");
                return 0;
            }
            if (MessageBox.Show("Удалить эту версию Wither? Сборки, миры и настройки останутся на диске.",
                                "Wither", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return 0;
            var helper = Temp() + ".exe";
            File.Copy(Application.ExecutablePath, helper);
            Process.Start(new ProcessStartInfo(helper, "--remove-confirmed " + Process.GetCurrentProcess().Id) { UseShellExecute = false });
            return 0;
#elif LEGACY_BRIDGE
            return RunLegacyBridge(args);
#elif PORTABLE
            return RunPortable();
#else
            Application.Run(new SetupForm());
            return 0;
#endif
        } catch (Exception ex) {
            if (Array.IndexOf(args,"--self-test") >= 0 || Array.IndexOf(args,"--verify-bundle") >= 0) {
                File.WriteAllText(Path.Combine(Path.GetTempPath(),"WitherPreview-PackageError.txt"),ex.ToString());
            } else {
#if LEGACY_BRIDGE
                if (args.Length>0 && args[0]=="--wither-update-ready") { Console.Error.WriteLine(ex.ToString()); return 11; }
#endif
                MessageBox.Show(ex.Message, "Wither", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            return 1;
        }
    }

#if LEGACY_BRIDGE
    static int RunLegacyBridge(string[] args) {
        var home=Path.GetDirectoryName(Application.ExecutablePath);
        AssertNoLinks(home);
        string upgrade=null, link=null;
        string supervision=null;
        if(args.Length==2 && args[0]=="--wither-update-ready") {
            Guid nonce;
            var targetName=Path.GetFileName(Application.ExecutablePath);
            if(!Guid.TryParseExact(args[1],"N",out nonce) || nonce.ToString("N")!=args[1] ||
               !String.Equals(Path.GetExtension(targetName),".exe",StringComparison.OrdinalIgnoreCase)) return 12;
            upgrade=Path.Combine(home,".wither-update-"+args[1]);
            AssertNoLinks(upgrade);
            foreach(var name in new[]{"target.name","worker.ready","apply","previous.exe"}) {
                var file=Path.Combine(upgrade,name);
                AssertNoLinks(file);
                if(!File.Exists(file)) return 12;
            }
            var marker=Path.Combine(upgrade,"target.name");
            if(new FileInfo(marker).Length>128 || !String.Equals(File.ReadAllText(marker),targetName,StringComparison.OrdinalIgnoreCase)) return 12;
#if WITHER_WINDOWS_GITHUB_UPDATER
        } else if(args.Length==3 && (args[0]=="--wither-owned-supervised-boot" || args[0]=="--wither-owned-restored-boot")) {
            if(!AuthorizeGitHubProbe(home,args[1],args[2],args[0]=="--wither-owned-restored-boot"))return 17;
            supervision=args[1]+" "+args[2];
#endif
        } else if(args.Length==2 && args[0]=="--discord-link") {
            link=args[1];
            if(link.Length>190 || !link.StartsWith("wither-offic://open/",StringComparison.Ordinal) ||
               !System.Text.RegularExpressions.Regex.IsMatch(link,@"\A[A-Za-z0-9:/_-]+\z")) return 13;
        } else if(args.Length!=0) return 13;

        var installed=VerifiedRegisteredBridge(home);
        if(installed==null) return RunBridgeChild(home,upgrade,link,null,null);
        var local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        using(var user=WindowsIdentity.GetCurrent())
        using(var sha=SHA256.Create()) {
            var sid=user.User==null?Environment.UserName:user.User.Value;
            var suffix=BitConverter.ToString(sha.ComputeHash(Encoding.UTF8.GetBytes(sid))).Replace("-","").Substring(0,24);
            using(var lifecycle=new Mutex(false,@"Local\Wither.Desktop."+suffix)) {
                bool acquired;
                try {acquired=lifecycle.WaitOne(0);}
                catch(AbandonedMutexException) {acquired=true;}
                if(!acquired) {
                    // Let the already-running launcher receive an explicit Discord link using its
                    // authenticated local IPC; do not start a second managed owner.
                    if(link!=null) return RunBridgeChild(home,null,link,installed,null);
                    if(upgrade==null && supervision==null) { SignalDesktopWake(DesktopWakeName(sid,installed)); return 0; }
                    return 15;
                }
                try {
                    var wakeName=DesktopWakeName(sid,installed);
                    using(var wake=CreateDesktopWake(wakeName,upgrade==null && supervision==null)) {
                        if(wake==null)return upgrade==null && supervision==null?0:15;
                        var path=Path.Combine(local,"Wither","data","config","manager.lock");
                        AssertNoLinks(path);
                        Directory.CreateDirectory(Path.GetDirectoryName(path));
                        using(var marker=new FileStream(path,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None))
                        using(var maintenance=new EventWaitHandle(false,EventResetMode.AutoReset,@"Local\Wither.Setup.Close."+installed))
                        using(var forceMaintenance=new EventWaitHandle(false,EventResetMode.AutoReset,@"Local\Wither.Setup.ForceClose."+installed)) {
                            maintenance.Reset();
                            forceMaintenance.Reset();
                            // Same ownership check as the standalone Wither setup. A foreign
                            // protocol handler is never replaced, and this cannot block game start.
                            try { DiscordProtocol.Register(Registry.CurrentUser,DiscordProtocol.Path,Application.ExecutablePath,LegacyExecutable); }
                            catch(IOException) {}
                            catch(UnauthorizedAccessException) {}
                            catch(System.Security.SecurityException) {}
#if WITHER_WINDOWS_GITHUB_UPDATER
                            if(supervision!=null)return RunBridgeChild(home,null,null,installed,maintenance,supervision,wakeName);
#endif
                            return RunBridgeChild(home,upgrade,link,installed,maintenance,null,wakeName);
                        }
                    }
                } finally {lifecycle.ReleaseMutex();}
            }
        }
    }

    static string VerifiedRegisteredBridge(string home) {
        if(!String.Equals(Path.GetFileName(Application.ExecutablePath),"Wither.exe",StringComparison.OrdinalIgnoreCase)) return null;
        using(var reg=Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\Wither")) {
            if(reg==null || !String.Equals(reg.GetValue("InstallLocation") as string,home,StringComparison.OrdinalIgnoreCase)) return null;
            var id=reg.GetValue("WitherId") as string;
            Guid value;
            var marker=Path.Combine(home,".wither-install-v1");
            AssertNoLinks(marker);
            if(!Guid.TryParseExact(id,"N",out value) || !File.Exists(marker) ||
               new FileInfo(marker).Length!=50 || File.ReadAllText(marker)!="Wither.Install.v1:"+id)
                throw new IOException("Не удалось подтвердить зарегистрированную папку Wither.");
            return id;
        }
    }

    static int RunBridgeChild(string home,string upgrade,string link,string installed,EventWaitHandle maintenance,string supervision=null,string wakeName=null) {
        var local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
#if WITHER_WINDOWS_GITHUB_UPDATER
        if(upgrade==null && link==null && maintenance!=null && installed!=null && supervision==null) {
            var recoveryLane=Path.Combine(home,".wither-bridge-switch-v1");
            AssertNoLinks(recoveryLane);
            if(Directory.Exists(recoveryLane))return TrySendGitHubPreprobeRecovery(home,installed)?0:17;
        }
#endif
        var oldData=Path.Combine(home,"WitherCCData");
        var data=installed==null || Directory.Exists(oldData)?oldData:Path.Combine(local,"Wither","WitherCCData");
        var runtime=Path.Combine(installed==null?Path.Combine(home,".WitherRuntime"):Path.Combine(local,"Wither","QtRuntime"),Version+"-"+PayloadDigest());
        AssertNoLinks(data);
        EnsureRuntime(runtime);
        Directory.CreateDirectory(data);
        var nonceText=Guid.NewGuid().ToString();
        string arguments="--portable-data "+Quote(data);
        if(upgrade!=null || supervision!=null) arguments+=" --legacy-migration-frame "+nonceText;
        var legacyHome=link==null && supervision==null ? FindLegacyLibrary(installed==null?home:Path.Combine(local,"Wither")) : null;
        if(legacyHome!=null) arguments+=" --wpf-import-home "+Quote(legacyHome);
        if(link!=null) arguments+=" --discord-link "+Quote(link);
        var exe=Executable(runtime);
        var launchInfo=new ProcessStartInfo(exe,arguments) {
            WorkingDirectory=Path.GetDirectoryName(exe),UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=upgrade!=null || supervision!=null
        };
        // Propagate maintenance only to the registered child while we hold its lifecycle lock.
        launchInfo.EnvironmentVariables.Remove("WITHER_SETUP_MAINTENANCE_ID");
        BindDesktopWake(launchInfo,wakeName);
        if(installed!=null && maintenance!=null) launchInfo.EnvironmentVariables["WITHER_SETUP_MAINTENANCE_ID"]=installed;
#if WITHER_WINDOWS_GITHUB_UPDATER
        // Ordinary registered launch path, compiled only in this isolated
        // review. No caller path makes an app the registered owner.
        if(upgrade==null && link==null && maintenance!=null && installed!=null && supervision==null) {
            var outcome=TryRunGitHubOwnedChild(exe,launchInfo,installed);
            if(outcome.HasValue)return outcome.Value;
            // Null means enrollment unavailable or a known, pre-transfer
            // refusal after clean Qt exit; continue once without update pipes.
        }
#endif
        using(var child=Process.Start(launchInfo)) {
#if WITHER_WINDOWS_GITHUB_UPDATER
            if(supervision!=null)return ReportGitHubProbe(child,exe,nonceText,supervision,maintenance);
#endif
            if(upgrade==null) return WaitForManagedChild(child,maintenance);
            var expected="WITHER_QT_FRAME "+nonceText+" "+child.Id.ToString(System.Globalization.CultureInfo.InvariantCulture);
            var first=child.StandardOutput.ReadLineAsync();
            if(!first.Wait(15000) || first.Result!=expected || child.HasExited) {
                if(!child.HasExited) child.CloseMainWindow();
                return 14;
            }
            var ready=Path.Combine(upgrade,"app.ready");
            using(var file=new FileStream(ready,FileMode.CreateNew,FileAccess.Write,FileShare.Read)) {
                var receipt=System.Text.Encoding.ASCII.GetBytes(expected+"\n");
                file.Write(receipt,0,receipt.Length);
                file.Flush(true);
            }
            return WaitForManagedChild(child,maintenance);
        }
    }

#if WITHER_WINDOWS_GITHUB_UPDATER
    static int? TryRunGitHubOwnedChild(string exe,ProcessStartInfo normal,string owner) {
        string digest;
        using(var image=File.Open(exe,FileMode.Open,FileAccess.Read,FileShare.Read))
        using(var sha=SHA256.Create())digest=BitConverter.ToString(sha.ComputeHash(image)).Replace("-","");
        RetailInstalledStartupProvider.PreparedApply apply;
        var state=RetailInstalledStartupProvider.PrepareGitHubInstalledApply(PayloadDigest().ToUpperInvariant(),digest,out apply);
        if(state==RetailInstalledStartupProvider.ApplyResult.PendingExists)return 17;
        if(state!=RetailInstalledStartupProvider.ApplyResult.AwaitingOwnedQtClose||apply==null)return null;
        using(apply){
            var launch=new ProcessStartInfo(exe,normal.Arguments+" --wither-owned-github-update"){
                UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=normal.WorkingDirectory,
                RedirectStandardInput=true,RedirectStandardOutput=true
            };
            launch.EnvironmentVariables["WITHER_SETUP_MAINTENANCE_ID"]=owner;
            BindDesktopWake(launch,normal.EnvironmentVariables["WITHER_DESKTOP_WAKE_EVENT"]);
            using(var child=Process.Start(launch)){
                if(child==null)return 16;
                RetailInstalledStartupProvider.SignedApplyPermit permit;
                state=apply.ObserveOwnedQtClose(child,out permit);
                if(state!=RetailInstalledStartupProvider.ApplyResult.Authorized||permit==null){
                    if(!child.HasExited){child.WaitForExit();return child.ExitCode;}
                    if(apply.HadAuthenticatedUpdateIntent&&child.ExitCode==0)return null;
                    if(child.ExitCode==173)return null; // No Setup was ever launched: a partial proposal from a nonzero Qt exit is inadmissible.
                    return child.ExitCode; // ordinary close never opens a second window
                }
                var transfer=apply.SendOneAuthorizedGitHubApply(permit);
                if(transfer==RetailInstalledStartupProvider.PreparedApply.GitHubTransferResult.Accepted)return 0;
                if(transfer==RetailInstalledStartupProvider.PreparedApply.GitHubTransferResult.Refused)return null;
                // Do not open a second client with an ambiguous live installer.
                return 17;
            }
        }
    }
#endif

    static int WaitForManagedChild(Process child,EventWaitHandle maintenance) {
        if(maintenance==null)return 0;
        // Keep the install lock until Qt exits after handling the scoped event.
        // Never just kill the wrapper: that would abandon its live Qt child.
        child.WaitForExit();
        return child.ExitCode;
    }

    static string FindLegacyLibrary(string executableHome) {
        try {
            var local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            var installed=Path.Combine(local,"Programs","Wither");
            var home=executableHome;
            if(String.Equals(home,installed,StringComparison.OrdinalIgnoreCase)) {
                var mark=Path.Combine(home,".wither-install-v1");
                AssertNoLinks(mark);
                Guid id;
                if(File.Exists(mark) && new FileInfo(mark).Length==50 &&
                   File.ReadAllText(mark).StartsWith("Wither.Install.v1:",StringComparison.Ordinal) &&
                   Guid.TryParseExact(File.ReadAllText(mark).Substring(18),"N",out id))
                    home=Path.Combine(local,"Wither");
            }
            var index=Path.Combine(home,"data","game","instances.json");
            AssertNoLinks(index);
            return File.Exists(index)?home:null;
        } catch(IOException) {return null;} catch(UnauthorizedAccessException) {return null;}
    }

#endif
    // Both portable and installed launches may reuse an extracted cache. The
    // marker identifies our directory, but never vouches for executable bytes.
    internal static void EnsureRuntime(string runtime) {
        AssertNoLinks(runtime);
        if(!Directory.Exists(runtime)) Install(runtime);
        AssertNoLinks(runtime);
        CheckTree(runtime);
        if(!OwnedRuntime(runtime)) throw new IOException("Не удалось подтвердить папку Wither.");
        Verify();
        var expected=new System.Collections.Generic.HashSet<string>(StringComparer.OrdinalIgnoreCase);
        expected.Add(Path.Combine(runtime,Marker));
        using(var bytes=Asset("bundle.zip")) using(var zip=new ZipArchive(bytes,ZipArchiveMode.Read)) {
            long remaining=BundleLimit;
            if(zip.Entries.Count>20000) throw new InvalidDataException("Комплект Wither слишком большой.");
            foreach(var row in zip.Entries) {
                CheckEntry(row,ref remaining);
                string file=SafeDestination(runtime,row.FullName);
                if(row.FullName.EndsWith("/")) continue;
                if(!expected.Add(file) || !File.Exists(file) || new FileInfo(file).Length!=row.Length)
                    throw new IOException("Состав файлов Wither не совпадает с комплектом.");
                using(var embedded=row.Open()) using(var installed=File.OpenRead(file)) using(var sha=SHA256.Create()) {
                    var actual=sha.ComputeHash(installed);
                    using(var digest=new CryptoStream(Stream.Null,sha,CryptoStreamMode.Write)) {
                        CopyExact(embedded,digest,row.Length);
                        digest.FlushFinalBlock();
                        if(!System.Linq.Enumerable.SequenceEqual(sha.Hash,actual))
                            throw new IOException("Контрольная сумма файла Wither не совпала.");
                    }
                }
            }
        }
        if(Directory.GetFiles(runtime,"*",SearchOption.AllDirectories).Length!=expected.Count)
            throw new IOException("В папке Wither есть посторонние файлы.");
    }
    const long BundleLimit=1024L*1024*1024;
    static void CheckEntry(ZipArchiveEntry entry,ref long remaining) {
        if(entry.Length<0 || entry.Length>remaining || (entry.FullName.EndsWith("/") && entry.Length!=0))
            throw new InvalidDataException("Недопустимый размер файла Wither.");
        remaining-=entry.Length;
    }
    internal static void CopyExact(Stream input,Stream output,long left) {
        if(left<0 || left>BundleLimit) throw new InvalidDataException();
        var buffer=new byte[65536];
        while(left>0) {
            int n=input.Read(buffer,0,(int)Math.Min(left,buffer.Length));
            if(n<=0) throw new InvalidDataException("Неполный файл Wither.");
            output.Write(buffer,0,n);
            left-=n;
        }
        if(input.ReadByte()!=-1) throw new InvalidDataException("Размер файла Wither не совпал.");
    }

    static FileStream OpenLifecycle() {
        AssertNoLinks(InstallRoot);
        Directory.CreateDirectory(InstallRoot);
        var guard=Path.Combine(InstallRoot,".wither-lifecycle.lock");
        AssertNoLinks(guard);
        return new FileStream(guard,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None);
    }
    static Stream Asset(string name) {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        if (stream == null) throw new IOException("Комплект Wither неполный.");
        return stream;
    }
    static string PayloadDigest() {
        using (var s = Asset("bundle.sha256")) using (var r = new StreamReader(s)) {
            var value=r.ReadToEnd().Trim();
            if (!System.Text.RegularExpressions.Regex.IsMatch(value,@"\A[0-9a-fA-F]{64}\z")) throw new InvalidDataException("Invalid package digest.");
            return value;
        }
    }
    static void Verify() {
        using (var s = Asset("bundle.zip")) using (var sha = SHA256.Create()) {
            var computed = BitConverter.ToString(sha.ComputeHash(s)).Replace("-","");
            if (!String.Equals(computed, PayloadDigest(), StringComparison.OrdinalIgnoreCase))
                throw new IOException("Проверка комплекта Wither не прошла.");
        }
    }
    static void AssertNoLinks(string path) {
        for (var item = new DirectoryInfo(Path.GetFullPath(path)); item != null; item = item.Parent)
            if (item.Exists && (item.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Выбранная папка перенаправлена. Выбери обычную локальную папку.");
        if (File.Exists(path) && (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Нельзя менять файл через ссылку.");
    }
    static bool OwnedRuntime(string runtime) {
        var mark = Path.Combine(runtime,Marker);
        return Directory.Exists(runtime) && File.Exists(Executable(runtime)) && File.Exists(mark) &&
               new FileInfo(mark).Length <= 128 && File.ReadAllText(mark) == Identity;
    }
    static void CheckTree(string root,int depth=0) {
        if(depth>64) throw new IOException("Слишком глубокая вложенность папок Wither.");
        foreach (var path in Directory.GetFileSystemEntries(root)) {
            var bits = File.GetAttributes(path);
            if ((bits & FileAttributes.ReparsePoint) != 0) throw new IOException("Найдена ссылка внутри папки Wither. Операция отменена.");
            if ((bits & FileAttributes.Directory) != 0) CheckTree(path,depth+1);
        }
    }
    static void DeleteOwnedRuntime(string runtime) {
        AssertNoLinks(runtime);
        if (!OwnedRuntime(runtime)) throw new IOException("Не удаляю неизвестную папку.");
        CheckTree(runtime);
        Directory.Delete(runtime,true);
    }
    static void RefuseRunning(string runtime) {
        var executable = Executable(runtime);
        foreach (var process in Process.GetProcessesByName("Wither")) {
            using (process) {
                try {
                    if (String.Equals(executable, process.MainModule.FileName, StringComparison.OrdinalIgnoreCase))
                        throw new IOException("Сначала закрой эту версию Wither, затем повтори.");
                } catch (System.ComponentModel.Win32Exception) { }
                  catch (InvalidOperationException) { }
            }
        }
    }
    internal static string SafeDestination(string stage,string name) {
        if (String.IsNullOrWhiteSpace(name) || name.StartsWith("/") || name.IndexOf('\\') >= 0 ||
            name.IndexOf(':') >= 0 || name.IndexOf('\0') >= 0) throw new InvalidDataException("Недопустимый путь в комплекте.");
        var parts=(name.EndsWith("/") ? name.Substring(0,name.Length-1) : name).Split('/');
        if(parts.Length>64) throw new InvalidDataException("Слишком длинный путь в комплекте.");
        foreach (var part in parts)
            if (String.IsNullOrEmpty(part) || part == "." || part == ".." ||
                System.Text.RegularExpressions.Regex.IsMatch(part.Split('.')[0].Trim(),
                    @"\A(CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9¹²³]|LPT[1-9¹²³])\z",
                    System.Text.RegularExpressions.RegexOptions.IgnoreCase | System.Text.RegularExpressions.RegexOptions.CultureInvariant) ||
                part.EndsWith(".") || part.EndsWith(" ") || part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
                throw new InvalidDataException("Недопустимый путь в комплекте.");
        var destination = Path.GetFullPath(Path.Combine(stage,name.Replace('/',Path.DirectorySeparatorChar)));
        if (!destination.StartsWith(stage + Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Файл лежит вне папки установки.");
        return destination;
    }
    static void Install(string runtime) {
        runtime = Path.GetFullPath(runtime);
        AssertNoLinks(runtime);
        var parent = Path.GetDirectoryName(runtime);
        Directory.CreateDirectory(parent);
        var lockPath = Path.Combine(parent,".wither-install.lock");
        AssertNoLinks(lockPath);
        using (var mutex = new FileStream(lockPath,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None)) {
            RefuseRunning(runtime);
            if (Directory.Exists(runtime)) {
                if (!OwnedRuntime(runtime)) throw new IOException("Папка занята другим приложением. Файлы не изменены.");
                CheckTree(runtime);
            }
            Verify();
            var token=Guid.NewGuid().ToString("N");
            var stage=Path.Combine(parent,".wither-stage-"+token);
            var old=Path.Combine(parent,".wither-previous-"+token);
            Directory.CreateDirectory(stage);
            bool moved=false;
            try {
                using (var stream=Asset("bundle.zip")) using (var zip=new ZipArchive(stream,ZipArchiveMode.Read)) {
                    long remaining=BundleLimit;
                    if (zip.Entries.Count>20000) throw new InvalidDataException("Комплект Wither слишком большой.");
                    foreach (var entry in zip.Entries) {
                        CheckEntry(entry,ref remaining);
                        var file=SafeDestination(stage,entry.FullName);
                        if (entry.FullName.EndsWith("/")) { Directory.CreateDirectory(file); continue; }
                        Directory.CreateDirectory(Path.GetDirectoryName(file));
                        using (var input=entry.Open()) using (var output=new FileStream(file,FileMode.CreateNew,FileAccess.Write,FileShare.None)) CopyExact(input,output,entry.Length);
                    }
                }
                if (!File.Exists(Executable(stage)) || !File.Exists(Path.Combine(stage,"bin","Qt6Core.dll")))
                    throw new InvalidDataException("В комплекте нет Wither или библиотек Qt.");
                using(var marker=new FileStream(Path.Combine(stage,Marker),FileMode.CreateNew,FileAccess.Write,FileShare.None))
                using(var writer=new StreamWriter(marker)) writer.Write(Identity);
                if (Directory.Exists(runtime)) { Directory.Move(runtime,old); moved=true; }
                try { Directory.Move(stage,runtime); }
                catch {
                    if (moved && !Directory.Exists(runtime)) Directory.Move(old,runtime);
                    throw;
                }
                if (moved) { try { DeleteOwnedRuntime(old); } catch (IOException) { /* Valid rollback copy remains. */ }
                             catch (UnauthorizedAccessException) { } }
            } finally {
                if (Directory.Exists(stage)) { CheckTree(stage); Directory.Delete(stage,true); }
            }
        }
    }
    // A signal only: no process commands, paths, messages or externally trusted input.
    // Session-local name and explicit current-user ACL, independent of Qt pipe naming.
    static string DesktopWakeName(string sid,string scope) {
        using(var sha=SHA256.Create())
            return @"Local\Wither.Desktop.Wake.v1."+BitConverter.ToString(
                sha.ComputeHash(Encoding.UTF8.GetBytes(sid+"\0"+scope))).Replace("-","").ToLowerInvariant();
    }
    static EventWaitHandle CreateDesktopWake(string name,bool nudgeExisting=true) {
        using(var identity=WindowsIdentity.GetCurrent()) {
            if(identity.User==null)throw new IOException("Cannot determine Wither desktop owner.");
            var acl=new System.Security.AccessControl.EventWaitHandleSecurity();
            acl.SetAccessRuleProtection(true,false);
            acl.AddAccessRule(new System.Security.AccessControl.EventWaitHandleAccessRule(identity.User,
                System.Security.AccessControl.EventWaitHandleRights.FullControl,System.Security.AccessControl.AccessControlType.Allow));
            bool created;
            var signal=new EventWaitHandle(false,EventResetMode.AutoReset,name,out created,acl);
            if(!created) {
                // A surviving Qt owner can still hold its event after a wrapper exits.
                using(signal){if(nudgeExisting)signal.Set();}
                return null;
            }
            return signal;
        }
    }
    static bool SignalDesktopWake(string name) {
        var age=Stopwatch.StartNew();
        do {
            try {
                using(var signal=EventWaitHandle.OpenExisting(name,System.Security.AccessControl.EventWaitHandleRights.Modify))
                    return signal.Set();
            } catch(WaitHandleCannotBeOpenedException) {
                Thread.Sleep(40); // primary still opening its protected event
            } catch(UnauthorizedAccessException) {return false;}
        } while(age.ElapsedMilliseconds<1400);
        return false; // don't launch a second owner if it isn't responsive
    }
    static void BindDesktopWake(ProcessStartInfo launch,string wakeName) {
        launch.EnvironmentVariables.Remove("WITHER_DESKTOP_WAKE_EVENT");
        if(wakeName!=null)launch.EnvironmentVariables["WITHER_DESKTOP_WAKE_EVENT"]=wakeName;
    }
    static int RunPortable() {
        var home=Path.GetDirectoryName(Application.ExecutablePath);
        using(var identity=WindowsIdentity.GetCurrent()){
            if(identity.User==null)throw new IOException("Cannot determine Wither portable owner.");
            var wakeName=DesktopWakeName(identity.User.Value,"portable:"+Path.GetFullPath(home).ToUpperInvariant());
            using(var lifecycle=new Mutex(false,wakeName+".owner")){
                bool acquired;
                try{acquired=lifecycle.WaitOne(0);}catch(AbandonedMutexException){acquired=true;}
                if(!acquired){SignalDesktopWake(wakeName);return 0;}
                try {
                    using(var wake=CreateDesktopWake(wakeName)){
                        if(wake==null)return 0;
                        var runtime=Path.Combine(home,".WitherRuntime",Version+"-"+PayloadDigest());
                        var data=Path.Combine(home,"WitherData");
                        AssertNoLinks(data);
                        EnsureRuntime(runtime);
                        Directory.CreateDirectory(data);
                        var launch=new ProcessStartInfo(Executable(runtime),"--portable-data "+Quote(data)){
                            WorkingDirectory=Path.Combine(runtime,"bin"),UseShellExecute=false
                        };
                        launch.EnvironmentVariables.Remove("WITHER_SETUP_MAINTENANCE_ID");
                        BindDesktopWake(launch,wakeName);
                        using(var child=Process.Start(launch)){
                            if(child==null)return 16;
                            child.WaitForExit();
                            return child.ExitCode;
                        }
                    }
                }finally{lifecycle.ReleaseMutex();}
            }
        }
    }
    static void StartWither(string runtime,string data) {
        var args=String.IsNullOrEmpty(data)?"":"--portable-data "+Quote(data);
        Process.Start(new ProcessStartInfo(Executable(runtime),args) {
            WorkingDirectory=Path.Combine(runtime,"bin"),UseShellExecute=false
        });
    }
    static void Register(string root,string menuRoot,string registryKey) {
        var app=Path.Combine(root,"app");
        var uninstall=Path.Combine(root,"WitherUninstall.exe");
        AssertNoLinks(uninstall);
        File.Copy(Path.Combine(app,"support","WitherUninstall.exe"),uninstall,true);
        AssertNoLinks(menuRoot);
        Directory.CreateDirectory(menuRoot);
        var link=Path.Combine(menuRoot,"Wither.lnk");
        AssertNoLinks(link);
        object shell=null, shortcut=null;
        try {
            shell=Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
            shortcut=shell.GetType().InvokeMember("CreateShortcut",BindingFlags.InvokeMethod,null,shell,new object[]{link});
            var type=shortcut.GetType();
            type.InvokeMember("TargetPath",BindingFlags.SetProperty,null,shortcut,new object[]{Executable(app)});
            type.InvokeMember("WorkingDirectory",BindingFlags.SetProperty,null,shortcut,new object[]{Path.Combine(app,"bin")});
            type.InvokeMember("Description",BindingFlags.SetProperty,null,shortcut,new object[]{"Wither"});
            type.InvokeMember("Save",BindingFlags.InvokeMethod,null,shortcut,new object[0]);
        } finally {
            if (shortcut!=null) Marshal.FinalReleaseComObject(shortcut);
            if (shell!=null) Marshal.FinalReleaseComObject(shell);
        }
        using (var key=Registry.CurrentUser.CreateSubKey(registryKey)) {
            key.SetValue("DisplayName","Wither");
            key.SetValue("DisplayVersion",Version+" Preview");
            key.SetValue("Publisher","Wither");
            key.SetValue("InstallLocation",root);
            key.SetValue("DisplayIcon",Executable(app));
            key.SetValue("UninstallString",Quote(uninstall));
            key.SetValue("NoModify",1,RegistryValueKind.DWord);
            key.SetValue("NoRepair",1,RegistryValueKind.DWord);
        }
    }
    static void VerifyProtocolDispatch(string runtime) {
        var executable=Executable(runtime);
        var command=DiscordProtocol.Invocation(executable);
        var invalid=command.Substring(Quote(executable).Length+1).Replace("%1","wither-offic://open/invalid");
        var valid="--discord-link-ui-test " + command.Substring(Quote(executable).Length+1).Replace("%1","wither-offic://open/friend/FreshGuest");
        foreach (var test in new[] {new { Arguments=invalid, ExitCode=34 },new { Arguments=valid, ExitCode=0 }}) {
            using (var process=Process.Start(new ProcessStartInfo(executable,test.Arguments) {
                WorkingDirectory=Path.Combine(runtime,"bin"),UseShellExecute=false,CreateNoWindow=true
            })) {
                if (!process.WaitForExit(20000)) { process.Kill(); process.WaitForExit(); throw new IOException("Packaged Discord test timed out."); }
                if (process.ExitCode!=test.ExitCode) throw new IOException("Packaged Discord test exit: "+process.ExitCode);
            }
        }
    }
    static int SelfTest() {
        var root=Temp();
        Directory.CreateDirectory(root);
        try {
            bool refused=false;
            try { SafeDestination(root,"../outside.txt"); } catch (InvalidDataException) { refused=true; }
            if (!refused) return 3;
            var runtime=Path.Combine(root,"app");
            var data=Path.Combine(root,"WitherData");
            Directory.CreateDirectory(data);
            var keep=Path.Combine(data,"world-test.txt");
            File.WriteAllText(keep,"keep");
#if UNINSTALL
            Directory.CreateDirectory(Path.Combine(runtime,"bin"));
            File.WriteAllText(Executable(runtime),"test");
            File.WriteAllText(Path.Combine(runtime,Marker),Identity);
#else
            Install(runtime);
            if (!OwnedRuntime(runtime)) return 4;
            Install(runtime);
#if PORTABLE
            EnsureRuntime(runtime);
#endif
#if !PORTABLE
            var testMenu=Path.Combine(root,"TestPrograms");
            var testKey=RegistryKey+"-Test-"+Guid.NewGuid().ToString("N");
            try {
                Register(root,testMenu,testKey);
                DiscordProtocol.SelfTest(root,Executable(runtime));
                VerifyProtocolDispatch(runtime);
                using (var key=Registry.CurrentUser.OpenSubKey(testKey)) {
                    if (key==null || (string)key.GetValue("DisplayName")!="Wither" ||
                        !File.Exists(Path.Combine(testMenu,"Wither.lnk"))) return 9;
                }
            } finally { Registry.CurrentUser.DeleteSubKeyTree(testKey,false); }
#endif
            foreach(var command in new[]{"--storage-test", "--smoke --library "+Quote(Path.Combine(runtime,"demo","instances.json"))}) {
                using (var p=Process.Start(new ProcessStartInfo(Executable(runtime),command+" --portable-data "+Quote(data)) {
                    WorkingDirectory=Path.Combine(runtime,"bin"), UseShellExecute=false, CreateNoWindow=true
                })) {
                    if (!p.WaitForExit(18000)) { p.Kill(); p.WaitForExit(); return 5; }
                    if (p.ExitCode!=0) return 5;
                }
            }
#endif
            DeleteOwnedRuntime(runtime);
            if (Directory.Exists(runtime) || File.ReadAllText(keep)!="keep") return 6;
            return 0;
        } finally { CheckTree(root); Directory.Delete(root,true); }
    }

    sealed class SetupForm : Form {
        Label status;
        Button apply, cancel;
        CheckBox launch;
        bool busy;
        public SetupForm() {
            Text="Wither"; StartPosition=FormStartPosition.CenterScreen;
            ClientSize=new Size(530,250); FormBorderStyle=FormBorderStyle.FixedDialog;
            MaximizeBox=false; AutoScaleMode=AutoScaleMode.Dpi; BackColor=Color.FromArgb(32,27,42); ForeColor=Color.FromArgb(246,239,254);
            Font=new Font("Segoe UI",10F); Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            var title=new Label {Text="Wither", Font=new Font("Segoe UI",22F,FontStyle.Bold),Location=new Point(24,18),AutoSize=true};
            status=new Label {Text="Установка предварительной версии для текущего пользователя.\nДействующая WPF-версия и её данные не изменятся.",
                Location=new Point(26,68),Size=new Size(475,46)};
            var folder=new Label {Text=InstallRoot,Location=new Point(26,119),AutoEllipsis=true,Size=new Size(475,28), ForeColor=Color.FromArgb(205,186,223)};
            launch=new CheckBox {Text="Запустить после установки",Checked=true,Location=new Point(26,153),AutoSize=true};
            apply=new Button {Text="Установить", Size=new Size(129,34), Location=new Point(374,196),FlatStyle=FlatStyle.Flat,
                BackColor=Color.FromArgb(217,184,250),ForeColor=Color.FromArgb(35,25,48)};
            cancel=new Button {Text="Отмена",Size=new Size(100,34),Location=new Point(260,196),FlatStyle=FlatStyle.Flat};
            Controls.AddRange(new Control[]{title,status,folder,launch,apply,cancel});
            AcceptButton=apply; CancelButton=cancel;
            cancel.Click+=delegate { if (!busy) Close(); };
            FormClosing+=delegate(object sender,FormClosingEventArgs e) { e.Cancel=busy; };
            apply.Click+=delegate {
                busy=true; apply.Enabled=false; cancel.Enabled=false; launch.Enabled=false; status.Text="Устанавливаем Wither…";
                ThreadPool.QueueUserWorkItem(delegate {
                    string error=null;
                    bool protocolTaken=true;
                    try {
                        using (OpenLifecycle()) {
                            var runtime=Path.Combine(InstallRoot,"app");
                            Install(runtime);
                            Register(InstallRoot,MenuRoot,RegistryKey);
                            protocolTaken=DiscordProtocol.Register(Registry.CurrentUser,DiscordProtocol.Path,Executable(runtime),LegacyExecutable);
                        }
                    }
                    catch (Exception ex) { error=ex.Message; }
                    BeginInvoke((MethodInvoker)delegate {
                        busy=false; cancel.Enabled=true;
                        if (error!=null) { status.Text=error; launch.Enabled=true; apply.Enabled=true; return; }
                        if (!protocolTaken) MessageBox.Show("Установлен Wither, но ссылки Discord оставлены другому приложению.", "Wither", MessageBoxButtons.OK, MessageBoxIcon.Information);
                        if (launch.Checked) {
                            try { StartWither(Path.Combine(InstallRoot,"app"),null); }
                            catch (Exception ex) { MessageBox.Show(ex.Message,"Wither",MessageBoxButtons.OK,MessageBoxIcon.Warning); }
                        }
                        Close();
                    });
                });
            };
        }
    }
}

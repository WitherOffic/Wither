#if WITHER_WINDOWS_GITHUB_UPDATER
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;

internal static partial class Bootstrap
{
    static bool Tx(string candidate){
        Guid parsed;return Guid.TryParseExact(candidate,"N",out parsed)&&parsed.ToString("N")==candidate;
    }
    [DllImport("kernel32.dll")] static extern IntPtr GetStdHandle(int n);
    [DllImport("kernel32.dll")] static extern uint GetFileType(IntPtr h);
    [DllImport("kernel32.dll")] static extern bool GetNamedPipeServerProcessId(IntPtr h,out uint id);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,EntryPoint="QueryFullProcessImageNameW")]
    static extern bool GithubBootQuery(Microsoft.Win32.SafeHandles.SafeProcessHandle h,int flags,StringBuilder name,ref int length);

    static string GitHubImageHash(string path){
        AssertNoLinks(path);
        using(var file=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.Read))
        using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(file)).Replace("-","");
    }
    static bool TrySendGitHubPreprobeRecovery(string home,string owner) {
        try {
            var lane=Path.Combine(home,".wither-bridge-switch-v1");
            foreach(var leaf in new[]{"restore-probe-started","restore-probe-result.dpapi","restore-bridge.exe"}) {
                var file=Path.Combine(lane,leaf);AssertNoLinks(file);
                if(File.Exists(file)||Directory.Exists(file))return false;
            }
            var path=Path.Combine(lane,"supervision-resume.dpapi"); AssertNoLinks(path);
            byte[] cipher;
            using(var record=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.Read)) {
                if(record.Length<64||record.Length>8192)return false;
                cipher=new byte[(int)record.Length];int used=0,n;
                while(used<cipher.Length&&(n=record.Read(cipher,used,cipher.Length-used))>0)used+=n;
                if(used!=cipher.Length)return false;
            }
            var bytes=ProtectedData.Unprotect(cipher,Encoding.ASCII.GetBytes("Wither supervised GitHub restart v1"),DataProtectionScope.CurrentUser);
            var note=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(new UTF8Encoding(false,true).GetString(bytes));
            var journal=note["Pending"] as Dictionary<string,object>; if(journal==null||note["Schema"].ToString()!="1")return false;
            var tx=journal["Transaction"] as string;
            var source=System.Windows.Forms.Application.ExecutablePath;
            var image=GitHubImageHash(source);
            if(!Tx(tx)||!object.Equals(journal["Owner"],owner)||!string.Equals(journal["Target"] as string,source,StringComparison.OrdinalIgnoreCase)||
               !((object.Equals(journal["Before"],image)&&object.Equals(journal["BeforeVersion"],Version))||
                 (object.Equals(journal["After"],image)&&object.Equals(journal["AfterVersion"],Version))))return false;
            var setup=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Wither","UpdateSlot-v1","handoff","WitherInstaller.exe");
            AssertNoLinks(setup);
            using(var staged=File.Open(setup,FileMode.Open,FileAccess.Read,FileShare.Read))
            using(var sha=SHA256.Create()) {
                if(!object.Equals(note["SetupSha256"],BitConverter.ToString(sha.ComputeHash(staged)).Replace("-","")))return false;
                byte[] entropy=new byte[32];using(var rng=RandomNumberGenerator.Create())rng.GetBytes(entropy);
                var nonce=BitConverter.ToString(entropy).Replace("-","").ToLowerInvariant();
                var launch=new ProcessStartInfo(setup,"--wither-github-recover-installed"){
                    UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=Path.GetDirectoryName(setup),
                    RedirectStandardInput=true,RedirectStandardOutput=true
                };
                using(var me=Process.GetCurrentProcess()) using(var child=Process.Start(launch)){
                    if(child==null)return false;
                    child.StandardInput.WriteLine(string.Format(CultureInfo.InvariantCulture,"WITHER_SETUP_RECOVER_GITHUB_V1 {0} {1} {2} {3} {4}",
                        owner,tx,nonce,me.Id,me.StartTime.ToUniversalTime().ToFileTimeUtc()));
                    child.StandardInput.Flush();child.StandardInput.Close();
                    var answer=System.Threading.Tasks.Task.Run(()=> {
                        var sb=new StringBuilder();
                        while(sb.Length<192){int ch=child.StandardOutput.Read();if(ch=='\n')return sb.ToString();if(ch<32||ch>126)return null;sb.Append((char)ch);}
                        return null;
                    });
                    return answer.Wait(12000)&&answer.Result=="WITHER_SETUP_RECOVER_GITHUB_ACK_V1 "+owner+" "+tx+" "+nonce;
                }
            }
        } catch(Exception e){
            if(e is IOException||e is UnauthorizedAccessException||e is CryptographicException||e is ArgumentException||
               e is KeyNotFoundException||e is AggregateException||e is InvalidOperationException||e is System.ComponentModel.Win32Exception)return false;
            throw;
        }
    }

    static bool AuthorizeGitHubProbe(string home,string transaction,string challenge,bool restoring) {
        if(!Tx(transaction)||!Tx(challenge))return false;
        try {
            var owner=VerifiedRegisteredBridge(home);
            if(owner==null)return false;
            var input=GetStdHandle(-10);var output=GetStdHandle(-11);
            uint peer,peer2;
            if(GetFileType(input)!=3 || GetFileType(output)!=3 || !GetNamedPipeServerProcessId(input,out peer) ||
               !GetNamedPipeServerProcessId(output,out peer2) || peer==0 || peer!=peer2)return false;
            var local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            var expectedSetup=Path.Combine(local,"Wither","UpdateSlot-v1","handoff","WitherInstaller.exe");
            using(var parent=Process.GetProcessById((int)peer)){
                var h=parent.SafeHandle;var name=new StringBuilder(32768);int size=name.Capacity;
                if(parent.HasExited||!GithubBootQuery(h,0,name,ref size)||
                   !string.Equals(name.ToString(),expectedSetup,StringComparison.OrdinalIgnoreCase))return false;
                var lane=Path.Combine(home,".wither-bridge-switch-v1");
                var admission=Path.Combine(lane,"supervision-resume.dpapi");AssertNoLinks(admission);
                byte[] cipher;
                using(var file=File.Open(admission,FileMode.Open,FileAccess.Read,FileShare.Read)){
                    if(file.Length<64||file.Length>8192)return false;
                    cipher=new byte[(int)file.Length];int n=0,r;
                    while(n<cipher.Length&&(r=file.Read(cipher,n,cipher.Length-n))>0)n+=r;
                    if(n!=cipher.Length)return false;
                }
                var plain=ProtectedData.Unprotect(cipher,Encoding.ASCII.GetBytes("Wither supervised GitHub restart v1"),DataProtectionScope.CurrentUser);
                var record=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(new UTF8Encoding(false,true).GetString(plain));
                var pending=record["Pending"] as Dictionary<string,object>;
                var self=System.Windows.Forms.Application.ExecutablePath;
                return pending!=null && record["Schema"].ToString()=="1" && object.Equals(pending["Transaction"],transaction) &&
                    object.Equals(pending["Owner"],owner) && string.Equals(pending["Target"] as string,self,StringComparison.OrdinalIgnoreCase) &&
                    object.Equals(pending[restoring?"BeforeVersion":"AfterVersion"],Version) && object.Equals(pending[restoring?"Before":"After"],GitHubImageHash(self)) &&
                    object.Equals(record["SetupSha256"],GitHubImageHash(expectedSetup)) && !parent.HasExited;
            }
        } catch(Exception e){
            if(e is IOException||e is UnauthorizedAccessException||e is CryptographicException||
               e is ArgumentException||e is InvalidOperationException||e is KeyNotFoundException||e is System.ComponentModel.Win32Exception)return false;
            throw;
        }
    }

    static int ReportGitHubProbe(Process child,string exactQt,string frameNonce,string liveChallenge,EventWaitHandle maintenance) {
        var h=child.SafeHandle;
        var name=new StringBuilder(32768);int size=name.Capacity;
        var parentPid=Process.GetCurrentProcess().Id.ToString(CultureInfo.InvariantCulture);
        var token=liveChallenge+" "+parentPid;
        try {
            if(child.HasExited)return ReportGitHubStopped(token);
            if(!GithubBootQuery(h,0,name,ref size)||!string.Equals(name.ToString(),exactQt,StringComparison.OrdinalIgnoreCase))return 17;
            var birth=child.StartTime.ToUniversalTime().ToFileTimeUtc();
            if(birth<=0)return 17;
            var frame=child.StandardOutput.ReadLineAsync();
            var received=frame.Wait(15000)?frame.Result:null;
            if(received=="WITHER_QT_FRAME "+frameNonce+" "+child.Id.ToString(CultureInfo.InvariantCulture)&&!child.HasExited) {
                Console.WriteLine("WITHER_GITHUB_SUPERVISED_FRAME "+token);Console.Out.Flush();
                return WaitForManagedChild(child,maintenance);
            }
            if(child.HasExited)return ReportGitHubStopped(token);
            // Never mutate if the Qt monitor cannot prove exact process closure.
            return 17;
        }catch(AggregateException){return child.HasExited?ReportGitHubStopped(token):17;}
        finally {GC.KeepAlive(h);}
    }
    static int ReportGitHubStopped(string token){
        Console.WriteLine("WITHER_GITHUB_SUPERVISED_STOPPED "+token);
        Console.Out.Flush();
        return 82;
    }
}
#endif

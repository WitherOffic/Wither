#if WITHER_WINDOWS_GITHUB_UPDATER
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherSetup;

internal static partial class SetupEngine
{
    sealed record GitHubRestartIntent(int Schema,BridgePending Pending,string SetupSha256,SetupRetailUpdateEnrollment.Receipt Previous);
    sealed record GitHubPreprobe(InstalledWither Current,GitHubRestartIntent Intent,string Lane,string Image,bool AlreadyPrevious,GitHubBootOutcome? DurableOutcome);

    static T? ReadGitHubRecoveryNote<T>(string path,byte[] purpose) {
        RejectLinks(path);
        using var file=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.Read);
        if(file.Length<64||file.Length>8192)return default;
        var bytes=new byte[(int)file.Length];file.ReadExactly(bytes);
        return JsonSerializer.Deserialize<T>(ProtectedData.Unprotect(bytes,purpose,DataProtectionScope.CurrentUser));
    }

    // Inspection is read-only and narrowly handles only the preprobe states.
    // A claim with a missing/ambiguous process outcome is intentionally excluded.
    static GitHubPreprobe? InspectGitHubPreprobe(SetupPaths paths) {
        try {
            var actual=InspectInstalled(paths);
            if(actual is null||paths!=SetupPaths.Current())return null;
            string home=ValidateTarget(paths,actual.Folder),live=Path.Combine(home,Exe),
                lane=Path.Combine(home,SwitchLane),backup=Path.Combine(lane,"previous-bridge.exe");
            foreach(var leaf in new[]{"restore-probe-started","restore-probe-result.dpapi","restore-bridge.exe"}) {
                var absent=Path.Combine(lane,leaf);RejectLinks(absent);
                if(File.Exists(absent)||Directory.Exists(absent))return null;
            }
            var pending=ReadGitHubRecoveryNote<BridgePending>(Path.Combine(lane,"pending.dpapi"),BridgeSealPurpose);
            var intent=ReadGitHubRecoveryNote<GitHubRestartIntent>(Path.Combine(lane,"supervision-resume.dpapi"),
                Encoding.ASCII.GetBytes("Wither supervised GitHub restart v1"));
            if(pending is null||intent is null||intent.Previous is null||intent.Schema!=1||intent.Pending!=pending||
               pending.Schema!=1||pending.Owner!=actual.Id||!Equal(pending.Target,live)||
               !Regex.IsMatch(pending.Transaction,@"\A[a-f0-9]{32}\z")||
               !Regex.IsMatch(intent.SetupSha256,@"\A[A-F0-9]{64}\z")||
               pending.After!=SetupPayload.Hashes().Launcher||pending.AfterVersion!=SetupPayload.Version.ToString(3))return null;
            var p=intent.Previous;
            var slot=ScopeForRecovery(paths,p,actual);
            if(slot is null||p.BootstrapSha256!=pending.Before||p.Version!=pending.BeforeVersion)return null;
            var localReceipt=ReadGitHubRecoveryNote<SetupRetailUpdateEnrollment.Receipt>(
                Path.Combine(slot,SetupRetailUpdateEnrollment.ReceiptName),
                Encoding.ASCII.GetBytes("Wither retail per-user GitHub ownership v3"));
            var setup=Path.Combine(slot,"handoff","WitherInstaller.exe");
            if(!Equal(Environment.ProcessPath??"",setup)||!SetupRetailUpdateEnrollment.HasRecoveryDirectoryIdentity(p))return null;
            foreach(var path in new[]{setup,live,backup,Path.Combine(home,RemoveExe)})RejectLinks(path);
            if(Bytes(setup)!=intent.SetupSha256||Bytes(backup)!=pending.Before||
               Bytes(Path.Combine(home,RemoveExe))!=p.UninstallerSha256)return null;
            string sha=Bytes(live);
            bool previous=sha==pending.Before&&actual.Version.ToString(3)==pending.BeforeVersion;
            if(!previous&&(sha!=pending.After||actual.Version.ToString(3)!=pending.AfterVersion))return null;
            GitHubBootOutcome? outcome=null;
            var started=Path.Combine(lane,"candidate-probe-started");
            var result=Path.Combine(lane,"candidate-probe-result.dpapi");
            RejectLinks(started);RejectLinks(result);
            if(File.Exists(started)||File.Exists(result)||Directory.Exists(started)||Directory.Exists(result)){
                if(!File.Exists(started)||!File.Exists(result))return null;
                outcome=ReadGitHubRecoveryNote<GitHubBootOutcome>(result,Encoding.ASCII.GetBytes("Wither GitHub supervised boot outcome v1"));
                if(outcome is null||outcome.Schema!=1||outcome.Restoring||outcome.Transaction!=pending.Transaction||
                   outcome.Result is not ("KnownStopped" or "FirstFrame")||outcome.ImageSha256!=pending.After||outcome.Pid<=0||outcome.Birth<=0||
                   !Regex.IsMatch(outcome.Challenge,@"\A[a-f0-9]{32}\z"))return null;
                using var claim=File.Open(started,FileMode.Open,FileAccess.Read,FileShare.Read);
                if(claim.Length!=65)return null;
                var expected=new byte[65];claim.ReadExactly(expected);
                if(Encoding.ASCII.GetString(expected)!=pending.Transaction+" "+outcome.Challenge)return null;
            }
            if(outcome?.Result=="FirstFrame"){
                if(previous)return null; // older image and candidate frame disagree
                var policy=GitHubPolicy(pending.AfterVersion,pending.After,p.UninstallerSha256);
                var updated=p with {Version=pending.AfterVersion,BootstrapSha256=pending.After,
                    PolicyIdentity=SetupRetailUpdateEnrollment.PolicyIdentity(policy)!};
                if(localReceipt!=p && localReceipt!=updated)return null;
            } else if(localReceipt!=p)return null;
            return new GitHubPreprobe(actual,intent,lane,live,previous,outcome);
        } catch(Exception ex) when(ex is IOException or UnauthorizedAccessException or CryptographicException or JsonException or ArgumentException) {return null;}
    }

    // Distinct private entry point, not yet invoked from any released Setup.
    internal static int RunGitHubPreprobeRecovery() {
        var paths=SetupPaths.Current();
        var wanted=InspectGitHubPreprobe(paths);
        if(wanted is null)return 87;
        var pending=wanted.Intent.Pending;
        using var staged=File.Open(Environment.ProcessPath!,FileMode.Open,FileAccess.Read,FileShare.Read);
        if(Convert.ToHexString(SHA256.HashData(staged))!=wanted.Intent.SetupSha256)return 87;
        if(!SetupBootstrapAdmission.VerifyGitHubRecoveryFromInheritedPipe(wanted.Image,pending.Owner,
            Convert.FromHexString(wanted.AlreadyPrevious?pending.Before:pending.After),pending.Transaction,
            ()=>InspectGitHubPreprobe(paths)==wanted))return 87;
        using var supervisor=new Mutex(false,LauncherMutexName(paths)+".GitHubSupervisor");
        using var launcher=new Mutex(false,LauncherMutexName(paths));
        bool owningSupervisor=false,owningLauncher=false;
        try {
            try{owningSupervisor=supervisor.WaitOne(0);}catch(AbandonedMutexException){owningSupervisor=true;}
            if(!owningSupervisor)return 90;
            try{owningLauncher=launcher.WaitOne(0);}catch(AbandonedMutexException){owningLauncher=true;}
            if(!owningLauncher||InspectGitHubPreprobe(paths)!=wanted)return 90;
            if(wanted.DurableOutcome?.Result=="FirstFrame"){
                var priorReceipt=wanted.Intent.Previous;
                SetupRetailUpdateEnrollment.RotateAfterProvenFrame(paths,pending.Owner,pending.Transaction,
                    GitHubPolicy(pending.BeforeVersion,pending.Before,priorReceipt.UninstallerSha256),
                    GitHubPolicy(pending.AfterVersion,pending.After,priorReceipt.UninstallerSha256));
                ArchiveGitHubLane(wanted.Current.Folder,wanted.Lane,pending.Transaction,"booted");
                launcher.ReleaseMutex();owningLauncher=false;
                using var exact=File.Open(wanted.Image,FileMode.Open,FileAccess.Read,FileShare.Read);
                if(Convert.ToHexString(SHA256.HashData(exact))!=pending.After)return 90;
                using var resumed=System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(wanted.Image){
                    WorkingDirectory=wanted.Current.Folder,UseShellExecute=false,CreateNoWindow=true
                });
                return resumed is null?90:0;
            }
            var oldVersion=Version.Parse(pending.BeforeVersion);
            var prior=wanted.Current with {Version=oldVersion};
            if(!wanted.AlreadyPrevious)
                RestoreAdmittedGitHubBridge(paths,prior,pending,wanted.Intent.Previous);
            if(InspectInstalled(paths)!=prior||Bytes(wanted.Image)!=pending.Before)return 90;
            // The restored Bootstrap must take the application lock itself.
            // The still-held supervisor prevents another recovery writer.
            launcher.ReleaseMutex();owningLauncher=false;
            if(ProbeAdmittedGitHubBridge(wanted.Image,pending.Before,wanted.Lane,pending.Transaction,true)!=GitHubBoot.Ready)
                return 90;
            ArchiveGitHubLane(prior.Folder,wanted.Lane,pending.Transaction,"restored");
            return 89;
        }finally{
            if(owningLauncher)launcher.ReleaseMutex();
            if(owningSupervisor)supervisor.ReleaseMutex();
        }
    }

    static SetupRetailUpdateEnrollment.Policy GitHubPolicy(string version,string image,string uninstaller)=>
        new(new Uri("https://api.github.com/repos/WitherOffic/Wither/releases/latest"),version,image,uninstaller);
    static string? ScopeForRecovery(SetupPaths paths,SetupRetailUpdateEnrollment.Receipt p,InstalledWither actual) {
        using var user=System.Security.Principal.WindowsIdentity.GetCurrent();
        var slot=Path.Combine(paths.Local,"Wither","UpdateSlot-v1");
        return p.Schema==3&&p.Enrolled&&p.Owner==actual.Id&&p.Sid==user.User?.Value&&Equal(p.Home,actual.Folder)&&
            Equal(p.Slot,slot)&&Equal(p.Profile,Path.Combine(paths.Local,"Wither","WitherCCData"))?slot:null;
    }
}
#endif

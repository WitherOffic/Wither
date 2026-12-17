#if WITHER_WINDOWS_GITHUB_UPDATER
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
namespace WitherSetup;

internal static partial class SetupEngine
{
    enum GitHubBoot { Ready, KnownStopped, Ambiguous }
    internal static int RunAdmittedGitHubUpdate()
    {
        using var authorization=SetupGitHubInstalledAdmission.TryAccept(CancellationToken.None);
        if(authorization is null)return 87; // Nothing consumed, explicit pre-transfer refusal.
        var f=SetupPaths.Current();
        var prior=InspectInstalled(f);
        if(prior is null||prior.Id!=authorization.Previous.Owner||
           prior.Version.ToString(3)!=authorization.Previous.Version||!Equal(prior.Folder,authorization.Previous.Home))return 90;
        using var action=new Mutex(false,LauncherMutexName(f)+".GitHubSupervisor");
        bool locked;
        try{locked=action.WaitOne(0);}catch(AbandonedMutexException){locked=true;}
        if(!locked)return 90;
        try {
            var pending=SwitchAdmittedGitHubBridge(f,prior,authorization);
            var app=Path.Combine(prior.Folder,Exe);
            var uninstaller=Path.Combine(prior.Folder,RemoveExe);
            var lane=Path.Combine(prior.Folder,SwitchLane);
            CheckOrdinaryGitHubPending(f,prior,pending,lane,authorization);
            switch(ProbeAdmittedGitHubBridge(app,pending.After,lane,pending.Transaction,false)){
                case GitHubBoot.Ready:
                    CheckOrdinaryGitHubPending(f,prior,pending,lane,authorization);
                    var gh=new Uri("https://api.github.com/repos/WitherOffic/Wither/releases/latest");
                    SetupRetailUpdateEnrollment.RotateAfterProvenFrame(f,prior.Id,pending.Transaction,
                        new SetupRetailUpdateEnrollment.Policy(gh,pending.BeforeVersion,pending.Before,authorization.Previous.UninstallerSha256),
                        new SetupRetailUpdateEnrollment.Policy(gh,pending.AfterVersion,pending.After,authorization.Previous.UninstallerSha256));
                    ArchiveGitHubLane(prior.Folder,lane,pending.Transaction,"booted");
                    return 0;
                case GitHubBoot.KnownStopped:
                    RestoreAdmittedGitHubBridge(f,prior,pending,authorization.Previous);
                    if(InspectInstalled(f)!=prior||Bytes(app)!=pending.Before||Bytes(uninstaller)!=authorization.Previous.UninstallerSha256)
                        return 90;
                    if(ProbeAdmittedGitHubBridge(app,pending.Before,lane,pending.Transaction,true)!=GitHubBoot.Ready)
                        return 90; // app restored; pending journal preserves any reopen ambiguity.
                    ArchiveGitHubLane(prior.Folder,lane,pending.Transaction,"restored");
                    return 89;
                default:
                    return 90; // retain exact pending state; never kill, overwrite or reopen on ambiguity.
            }
        }finally{action.ReleaseMutex();}
    }

    static void CheckOrdinaryGitHubPending(SetupPaths f,InstalledWither prior,BridgePending pending,string lane,
        SetupGitHubInstalledAdmission.Authorized authorization)
    {
        string request=Path.Combine(lane,"pending.dpapi"),save=Path.Combine(lane,"previous-bridge.exe");
        RejectLinks(request);RejectLinks(save);
        using var file=File.Open(request,FileMode.Open,FileAccess.Read,FileShare.Read);
        if(file.Length<64||file.Length>8192)throw new IOException("Unexpected GitHub update intent.");
        var bytes=new byte[(int)file.Length];file.ReadExactly(bytes);
        var recorded=JsonSerializer.Deserialize<BridgePending>(ProtectedData.Unprotect(bytes,BridgeSealPurpose,DataProtectionScope.CurrentUser));
        if(recorded!=pending||Bytes(save)!=pending.Before||
           Bytes(Path.Combine(prior.Folder,RemoveExe))!=authorization.Previous.UninstallerSha256||
           InspectInstalled(f)!=prior with {Version=authorization.Offer.Version})
            throw new IOException("Owned installation changed before the supervised frame.");
    }

    static GitHubBoot ProbeAdmittedGitHubBridge(string image,string expectedSha,string lane,string transaction,bool restoring)
    {
        RejectLinks(image);
        string challenge=Guid.NewGuid().ToString("N");
        string claim=Path.Combine(lane,restoring?"restore-probe-started":"candidate-probe-started");
        RejectLinks(claim);
        using var locked=File.Open(image,FileMode.Open,FileAccess.Read,FileShare.Read);
        if(expectedSha!=Convert.ToHexString(SHA256.HashData(locked)))return GitHubBoot.Ambiguous;
        using(var claimFile=new FileStream(claim,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
            claimFile.Write(Encoding.ASCII.GetBytes(transaction+" "+challenge));
            claimFile.Flush(true);
        }
        var launch=new ProcessStartInfo(image) {
            UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=Path.GetDirectoryName(image),
            RedirectStandardInput=true,RedirectStandardOutput=true
        };
        foreach(var arg in new[]{restoring?"--wither-owned-restored-boot":"--wither-owned-supervised-boot",transaction,challenge})launch.ArgumentList.Add(arg);
        using var child=Process.Start(launch)??throw new IOException("Could not begin the owned first-frame probe.");
        var childBirth=child.StartTime.ToUniversalTime().ToFileTimeUtc();
        var capture=Task.Run(()=>ReadGitHubBootFrame(child.StandardOutput));
        var token=transaction+" "+challenge+" "+child.Id.ToString(CultureInfo.InvariantCulture);
        string? reached;
        try { reached=capture.Wait(25000)?capture.Result:null; }
        catch(AggregateException){return GitHubBoot.Ambiguous;}
        bool firstFrame=reached=="WITHER_GITHUB_SUPERVISED_FRAME "+token && !child.HasExited;
        bool stopped=!firstFrame&&reached=="WITHER_GITHUB_SUPERVISED_STOPPED "+token &&
            child.WaitForExit(3000)&&child.ExitCode==82;
        if(!firstFrame&&!stopped)return GitHubBoot.Ambiguous;
        // Record a durable authenticated result BEFORE changing either the
        // receipt or journal. Never infer a result from a probe-started marker.
        var result=firstFrame?"FirstFrame":"KnownStopped";
        var receipt=new GitHubBootOutcome(1,transaction,challenge,restoring,child.Id,childBirth,expectedSha,result);
        byte[] secret=ProtectedData.Protect(JsonSerializer.SerializeToUtf8Bytes(receipt),
            Encoding.ASCII.GetBytes("Wither GitHub supervised boot outcome v1"),DataProtectionScope.CurrentUser);
        var durable=Path.Combine(lane,restoring?"restore-probe-result.dpapi":"candidate-probe-result.dpapi");
        RejectLinks(durable);
        using(var dst=new FileStream(durable,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
            dst.Write(secret);dst.Flush(true);
        }
        return firstFrame?GitHubBoot.Ready:GitHubBoot.KnownStopped;
    }

    sealed record GitHubBootOutcome(int Schema,string Transaction,string Challenge,bool Restoring,
        int Pid,long Birth,string ImageSha256,string Result);
    static string? ReadGitHubBootFrame(StreamReader reader) {
        var prefix=new StringBuilder();
        while(prefix.Length<192){
            var c=reader.Read();
            if(c=='\n')return prefix.ToString();
            if(c=='\r')return reader.Read()=='\n'?prefix.ToString():null;
            if(c<32||c>126)return null;
            prefix.Append((char)c);
        }
        return null;
    }

    static void ArchiveGitHubLane(string home,string lane,string transaction,string outcome) {
        var history=Path.Combine(home,".wither-bridge-"+outcome+"-"+transaction);
        RejectLinks(lane);RejectLinks(history);
        if(Directory.Exists(history)||File.Exists(history)||!SwitchFile(lane,history,0x8))
            throw new IOException("Could not durably settle GitHub transaction; recovery bytes retained.");
    }
}
#endif

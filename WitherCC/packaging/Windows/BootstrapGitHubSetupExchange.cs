using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Threading.Tasks;

internal static partial class RetailInstalledStartupProvider
{
    internal sealed partial class PreparedApply
    {
        bool githubTransferAttempted;
        internal enum GitHubTransferResult { Refused, Uncertain, Accepted }

        // Only a private permit issued from THIS exact owned, cleanly exited
        // Qt child can enter. No executable path, nonce or proposal from argv.
        // On ACK the ordinary Bootstrap caller must immediately exit normally,
        // releasing the registered lifecycle gate; Setup independently waits.
        internal GitHubTransferResult SendOneAuthorizedGitHubApply(SignedApplyPermit p)
        {
            if(githubTransferAttempted || !OwnsAuthorizedPermit(p) || !StillBefore())return GitHubTransferResult.Refused;
            githubTransferAttempted=true;
            var exact=Path.Combine(stage,"WitherInstaller.exe");
            if(p.InstallerPath!=exact || p.Before!=before || p.Owner!=owner || p.Home!=home)return GitHubTransferResult.Refused;
            var info=new ProcessStartInfo(exact,"--wither-github-installed-handoff"){
                UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=Path.GetDirectoryName(exact),
                RedirectStandardInput=true,RedirectStandardOutput=true
            };
            using(var me=Process.GetCurrentProcess()) using(var setup=Process.Start(info)){
                if(setup==null)return GitHubTransferResult.Refused;
                var wire=string.Format(CultureInfo.InvariantCulture,
                    "WITHER_SETUP_APPLY_GITHUB_V1 {0} {1} {2} {3} {4} {5} {6} {7} {8}",
                    p.Nonce,p.Owner,me.Id,me.StartTime.ToUniversalTime().ToFileTimeUtc(),
                    p.ClosedQtPid,p.ClosedQtBirth,p.Offer.Version,p.Offer.Size,p.Offer.Hash);
                try {
                    setup.StandardInput.WriteLine(wire);
                    setup.StandardInput.Flush();
                    setup.StandardInput.Close();
                } catch(IOException){return GitHubTransferResult.Uncertain;}
                var ack=Task.Run(()=>ReadGitHubAck(setup.StandardOutput));
                try {
                    if(!ack.Wait(20000))return GitHubTransferResult.Uncertain;
                    if(ack.Result=="WITHER_SETUP_APPLY_GITHUB_ACK_V1 "+p.Nonce+" "+p.Owner)return GitHubTransferResult.Accepted;
                    if(ack.Result==null && setup.WaitForExit(2000) && setup.ExitCode==87)return GitHubTransferResult.Refused;
                    return GitHubTransferResult.Uncertain;
                }catch(AggregateException){return GitHubTransferResult.Uncertain;}
            }
        }

        static string ReadGitHubAck(StreamReader reader)
        {
            var line=new StringBuilder();
            while(line.Length<160){
                var c=reader.Read();
                if(c=='\n')return line.ToString();
                if(c=='\r')return reader.Read()=='\n'?line.ToString():null;
                if(c<32 || c>126)return null;
                line.Append((char)c);
            }
            return null;
        }
    }
}

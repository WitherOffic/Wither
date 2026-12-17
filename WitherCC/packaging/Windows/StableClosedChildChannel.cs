using System;
using System.IO;
using System.Diagnostics;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
using System.Threading;
using System.Threading.Tasks;
using System.Text;
using System.Security.Cryptography;

internal static class StableClosedChildChannel
{
    const int FrameLimit=90000;
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern bool QueryFullProcessImageName(SafeProcessHandle process,int flags,StringBuilder name,ref int length);
    internal sealed class Witness {
        internal readonly string Owner,Nonce;
        internal readonly int ProcessId;
        internal readonly long Birth;
        internal readonly BootstrapInstallerAuthority.Release Offer;
        internal readonly byte[] Envelope;
        internal Witness(string owner,string nonce,int pid,long birth,BootstrapInstallerAuthority.Release offer,byte[] envelope) {
            Owner=owner;Nonce=nonce;ProcessId=pid;Birth=birth;Offer=offer;Envelope=envelope;
        }
    }
#if WITHER_BRIDGE_CAPSULE_DISPATCH_FIXTURE
    // Compiled only into the private-registration bridge fixture. The Setup child
    // must independently verify the exact still-live parent and explicitly ACK.
    internal static bool LaunchPinnedFixtureAndGetAck(BootstrapInstallerAuthority.InstallerLease lease,Witness witness,bool resume=false) {
        if(lease==null || witness==null)return false;
        using(var me=Process.GetCurrentProcess()) {
            var info=new ProcessStartInfo(lease.Path,resume?"--resume-discovered-bridge-fixture":"--apply-bootstrap-capsule-fixture"){
                UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=Path.GetDirectoryName(lease.Path),
                RedirectStandardInput=true,RedirectStandardOutput=true
            };
            using(var setup=Process.Start(info)) {
                if(setup==null)return false;
                var frame=String.Format(System.Globalization.CultureInfo.InvariantCulture,
                    (resume?"WITHER_SETUP_RESUME_V1":"WITHER_SETUP_APPLY_V1")+" {0} {1} {2} {3} {4} {5} {6}",witness.Nonce,witness.Owner,
                    me.Id,me.StartTime.ToUniversalTime().ToFileTimeUtc(),witness.ProcessId,witness.Birth,
                    Convert.ToBase64String(witness.Envelope));
                setup.StandardInput.WriteLine(frame);setup.StandardInput.Flush();setup.StandardInput.Close();
                var ack=Task.Run(()=>BoundedFrame(setup.StandardOutput));
                // After a genuine ACK the Setup child waits on the exact Bootstrap
                // process to exit and acquire the registry lifecycle mutex itself.
                return ack.Wait(8000) && ack.Result==(resume?"WITHER_SETUP_RESUME_ACK_V1 ":"WITHER_SETUP_APPLY_ACK_V1 ")+witness.Nonce+" "+witness.Owner;
            }
        }
    }
#endif
    static string BoundedFrame(StreamReader pipe) {
        var res=new StringBuilder();
        while(res.Length<FrameLimit) {
            int c=pipe.Read();
            if(c<0)return null;
            if(c=='\n')return res.ToString();
            if(c=='\r') {if(pipe.Read()!='\n')return null;return res.ToString();}
            if(c<32 || c>126)return null;
            res.Append((char)c);
        }
        return null;
    }
    static string Challenge() {
        var bytes=new byte[32];
        using(var rng=RandomNumberGenerator.Create())rng.GetBytes(bytes);
        return BitConverter.ToString(bytes).Replace("-","").ToLowerInvariant();
    }
    // Must be called by the same bootstrap that starts and owns this exact child
    // under the registered lifecycle lease, with private redirected stdout/stdin.
    // Return is an authenticated closed-child witness only; no Setup execution.
    // Real network recheck is always independent of the child proposal. The
    // helper takes only the already-owned Process object and fixed canonical API.
    internal static Witness WaitForGithubOffer(Process child,string exactImage,string owner,string currentVersion,out bool requested) {
        return WaitForOffer(child,exactImage,owner,currentVersion,BootstrapGitHubLatest.Fetch,out requested);
    }
#if WITHER_STOCK_APPLY_PIPE_REHEARSAL
    internal static Witness WaitForFixtureOffer(Process child,string exactImage,string owner,string currentVersion,string knownFixtureFile) {
        bool requested;
        return WaitForOffer(child,exactImage,owner,currentVersion, v=>{
            var fi=new FileInfo(knownFixtureFile);
            if(!fi.Exists || (fi.Attributes&FileAttributes.ReparsePoint)!=0 || fi.Length>16384)return null;
            var proof=File.ReadAllText(knownFixtureFile,Encoding.ASCII).Split('\n');
            long size;
            if(proof.Length!=3||!Int64.TryParse(proof[1],out size))return null;
            return new BootstrapInstallerAuthority.Release(proof[0],proof[2].ToUpperInvariant(),size);
        },out requested);
    }
#endif
    static Witness WaitForOffer(Process child,string exactImage,string owner,string currentVersion,Func<string,BootstrapInstallerAuthority.Release> authority,out bool requested) {
        requested=false;
        Guid parsed;
        if(!Guid.TryParseExact(owner,"N",out parsed) || parsed.ToString("N")!=owner || child.HasExited)return null;
        var hold=child.SafeHandle;
        var image=new StringBuilder(32768); int chars=image.Capacity;
        if(!QueryFullProcessImageName(hold,0,image,ref chars) ||
           !String.Equals(image.ToString(),exactImage,StringComparison.OrdinalIgnoreCase))return null;
        int pid=child.Id;
        long birth=child.StartTime.ToUniversalTime().ToFileTimeUtc();
        string nonce=Challenge();
        var input=child.StandardInput;
        input.WriteLine("WITHER_SETUP_CHALLENGE_V1 "+nonce);
        input.Flush();
        input.Close();
        var stdout=child.StandardOutput;
        // The child must close inherited handles before divergent subprocesses.
        // On host completion the first record is bounded, no second offer is adopted.
        var record=new TaskCompletionSource<string>();
        Task.Run(()=>{
            try {
                record.TrySetResult(BoundedFrame(stdout));
                // Keep draining unexpected/debug output. A full inherited pipe must
                // not prevent the real Qt window from completing normal shutdown.
                var drain=new char[4096];
                while(stdout.Read(drain,0,drain.Length)>0){}
            } catch(IOException) {record.TrySetResult(null);}
            catch(ObjectDisposedException) {record.TrySetResult(null);}
        });
        child.WaitForExit();
        if(child.ExitCode!=0 || !record.Task.Wait(1500))return null;
        var reply=record.Task.Result;
        if(reply==null)return null;
        var x=reply.Split(' ');
        int p;long b;
        if(x.Length!=8 || x[0]!="WITHER_SETUP_PROPOSAL_GITHUB_V1" || x[1]!=nonce || x[2]!=owner ||
           !Int32.TryParse(x[3],out p) || p!=pid || !Int64.TryParse(x[4],out b) || b!=birth)return null;
        Version installed,latest;
        long len;
        if(!Version.TryParse(currentVersion,out installed)||!Version.TryParse(x[5],out latest)||latest<=installed||
           !Int64.TryParse(x[6],System.Globalization.NumberStyles.None,System.Globalization.CultureInfo.InvariantCulture,out len)||
           len<=0||len>512L*1024*1024||x[7].Length!=64)return null;
        requested=true;
        var offer=authority(currentVersion);
        if(offer==null || offer.Version!=x[5] || offer.Size!=len ||
           !string.Equals(offer.Hash,x[7],StringComparison.OrdinalIgnoreCase))return null;
        GC.KeepAlive(hold);
                return new Witness(owner,nonce,pid,birth,offer,new byte[0]);
    }
}
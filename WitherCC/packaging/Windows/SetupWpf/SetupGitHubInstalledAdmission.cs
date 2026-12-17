using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
namespace WitherSetup;

internal static class SetupGitHubInstalledAdmission
{
    internal sealed record Authorized(string Nonce, SetupRetailUpdateEnrollment.Receipt Previous,
        ManagedInstallerAuthority.Offer Offer, FileStream ExactSetup) : IDisposable {
        public void Dispose()=>ExactSetup.Dispose();
    }

    // Ordinary production-shaped receiver seam. Explicit release feature still
    // disabled at App entry, and this method never replaces or launches anything.
    internal static Authorized? TryAccept(CancellationToken cancel)
    {
        var paths=SetupPaths.Current();
        if(SetupRetailUpdateEnrollment.OpenPreviousForGitHubHandoff(paths,out var held)
            !=SetupRetailUpdateEnrollment.Status.Bound || held is null)return null;
        using(held){
            var record=held.Binding;
            var expectedExe=Path.Combine(record.Home,SetupEngine.Exe);
            var expectedSetup=Path.Combine(record.Slot,"handoff","WitherInstaller.exe");
            if(!string.Equals(Environment.ProcessPath,expectedSetup,StringComparison.OrdinalIgnoreCase))return null;
            var lane=Path.Combine(record.Home,".wither-bridge-switch-v1");
            var stage=Path.GetDirectoryName(expectedSetup)!;
            FileStream? exact=null;
            bool transferred=false;
            try {
                SetupEngine.RejectLinks(stage);SetupEngine.RejectLinks(lane);
                var installed=SetupEngine.InspectInstalled(paths);
                if(installed is null||installed.Id!=record.Owner||
                   installed.Version.ToString(3)!=record.Version||Directory.Exists(lane)||File.Exists(lane))return null;
                var granted=SetupBootstrapAdmission.VerifyGitHubFromInheritedPipe(expectedExe,record.Owner,
                    Convert.FromHexString(record.BootstrapSha256),installed.Version,cancel, proposal=>{
                    if(proposal.Offer.Version!=SetupPayload.Version||SetupEngine.InspectInstalled(paths)!=installed||
                       Directory.Exists(lane)||File.Exists(lane))return false;
                    exact=ManagedInstallerAuthority.Retain(proposal.Offer,stage);
                    if(exact is null)return false;
                    // CreateNew consumes this exact inherited session before ACK.
                    // Consuming approval alone cannot touch an installation.
                    var consumed=Path.Combine(stage,"apply-consumed-"+proposal.Nonce[..32]);
                    SetupEngine.RejectLinks(consumed);
                    using var marker=new FileStream(consumed,FileMode.CreateNew,FileAccess.Write,FileShare.None);
                    marker.Write(Encoding.ASCII.GetBytes(proposal.Nonce));
                    marker.Flush(true);
                    return true;
                });
                if(granted is null||exact is null||SetupEngine.InspectInstalled(paths)!=installed||
                   Directory.Exists(lane)||File.Exists(lane))return null;
                var result=new Authorized(granted.Nonce,record,granted.Offer,exact);
                transferred=true;
                return result;
            } catch(Exception e) when(e is IOException or UnauthorizedAccessException or ArgumentException or
                                      CryptographicException or System.Security.SecurityException){return null;}
            finally {if(!transferred)exact?.Dispose();}
        }
    }
}

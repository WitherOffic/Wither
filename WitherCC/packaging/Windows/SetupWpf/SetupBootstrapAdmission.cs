using System.Net.Http;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32.SafeHandles;

namespace WitherSetup;

internal static class SetupBootstrapAdmission
{
    internal sealed record Closure(string Owner,string Nonce,uint OldQtPid,long OldQtBirth,
        ManagedInstallerAuthority.Offer Offer,byte[] Envelope);
    [StructLayout(LayoutKind.Sequential)] struct FileTime { public uint Low,High; }
    [DllImport("kernel32.dll")] static extern SafeProcessHandle OpenProcess(uint a,bool inherit,uint pid);
    [DllImport("kernel32.dll",SetLastError=true)] static extern bool GetNamedPipeServerProcessId(IntPtr pipe,out uint id);
    [DllImport("kernel32.dll")] static extern IntPtr GetStdHandle(int id);
    [DllImport("kernel32.dll")] static extern uint GetFileType(IntPtr h);
    [DllImport("kernel32.dll",EntryPoint="QueryFullProcessImageNameW",CharSet=CharSet.Unicode)]
    static extern bool QueryImage(SafeProcessHandle h,int flags,StringBuilder name,ref int length);
    [DllImport("kernel32.dll")] static extern bool GetProcessTimes(SafeProcessHandle h,out FileTime create,out FileTime exit,out FileTime kernel,out FileTime user);
    [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(SafeProcessHandle h,out uint code);
    [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(SafeProcessHandle h,uint ms);
    static long Time(FileTime t) => (long)(((ulong)t.High<<32)|t.Low);
    static bool ExactOwner(string s) => Guid.TryParseExact(s,"N",out var id) && id.ToString("N")==s;
    static bool Nonce(string s) => Regex.IsMatch(s,@"\A[0-9a-f]{64}\z",RegexOptions.CultureInvariant);

    // Caller obtains this from real registered ownership and a compiled allowlist.
    // The pinned issuer is NOT taken from stdin or a user-supplied path. Merely
    // knowing the IDs or a same-user DPAPI file does not create admission.
    internal static Closure? VerifyFromInheritedPipe(string registeredBridge,string registeredOwner,
        byte[] pinnedBridgeSha256,byte[] publisherSpki,Uri feed,Version actualInstalledVersion,bool resume=false,Func<Closure,bool>? preAck=null) {
        return VerifyCore(registeredBridge,registeredOwner,pinnedBridgeSha256,publisherSpki,feed,
            actualInstalledVersion,resume,preAck,false,CancellationToken.None);
    }

    // Private caller supplies registration-derived owner and compiled bridge pin, never CLI or environment.
    // No unsigned envelope is transported or trusted. Independently fetched canonical latest must agree.
    internal static Closure? VerifyGitHubFromInheritedPipe(string registeredBridge,string registeredOwner,
        byte[] pinnedBridgeSha256,Version actualInstalledVersion,CancellationToken cancel,Func<Closure,bool> preAck)
        => VerifyCore(registeredBridge,registeredOwner,pinnedBridgeSha256,Array.Empty<byte>(),null,
                      actualInstalledVersion,false,preAck,true,cancel);

    static Closure? VerifyCore(string registeredBridge,string registeredOwner,byte[] pinnedBridgeSha256,
        byte[] publisherSpki,Uri? feed,Version actualInstalledVersion,bool resume,Func<Closure,bool>? preAck,
        bool github,CancellationToken cancel) {
        if(!OperatingSystem.IsWindows() || !ExactOwner(registeredOwner) ||
           pinnedBridgeSha256.Length!=32 || !Path.IsPathFullyQualified(registeredBridge))return null;
        using var identity=WindowsIdentity.GetCurrent();
        if(new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator))return null;
        var pipe=GetStdHandle(-10); var ack=GetStdHandle(-11);
        if(pipe==IntPtr.Zero || pipe==new IntPtr(-1) || GetFileType(pipe)!=3 ||
           !GetNamedPipeServerProcessId(pipe,out uint pid) || pid==0 || pid==Environment.ProcessId ||
           ack==IntPtr.Zero || ack==new IntPtr(-1) || GetFileType(ack)!=3 || !GetNamedPipeServerProcessId(ack,out uint ackOwner) || ackOwner!=pid)return null;
        using var bootstrap=OpenProcess(0x00101000,false,pid);
        if(bootstrap.IsInvalid || WaitForSingleObject(bootstrap,0)!=258 ||
           !GetProcessTimes(bootstrap,out var created,out _,out _,out _))return null;
        var image=new StringBuilder(32768);int characters=image.Capacity;
        if(!QueryImage(bootstrap,0,image,ref characters) || !String.Equals(image.ToString(),registeredBridge,StringComparison.OrdinalIgnoreCase))return null;
        try {
            for(string? p=registeredBridge;p is not null;p=Path.GetDirectoryName(p))
                if((File.GetAttributes(p)&FileAttributes.ReparsePoint)!=0)return null;
            using(var mapped=File.Open(registeredBridge,FileMode.Open,FileAccess.Read,FileShare.Read))
                if(!CryptographicOperations.FixedTimeEquals(SHA256.HashData(mapped),pinnedBridgeSha256))return null;
            // Bind an anonymous inherited pipe to a verified process object, then
            // stop BEFORE any mutation if the producer fails to close normally.
            using var input=Console.OpenStandardInput();
            var reader=Task.Run(()=>ReadFrame(input));
            if(!reader.Wait(5000) || reader.Result is not {} line)return null;
            var parts=line.Split(' ');
            if(parts.Length!=(github?10:8) || parts[0]!=(github?"WITHER_SETUP_APPLY_GITHUB_V1":resume?"WITHER_SETUP_RESUME_V1":"WITHER_SETUP_APPLY_V1") || !Nonce(parts[1]) || parts[2]!=registeredOwner ||
               !UInt32.TryParse(parts[3],out uint sender) || sender!=pid ||
               !Int64.TryParse(parts[4],out long birth) || birth!=Time(created) ||
               !UInt32.TryParse(parts[5],out uint qt) ||
               !Int64.TryParse(parts[6],out long qtBirth) ||
               (resume?(qt!=0 || qtBirth!=0):(qt==0 || qt==pid || qtBirth<=0)))return null;
            byte[] envelope=Array.Empty<byte>();
            ManagedInstallerAuthority.Offer? offer;
            if(github){
                if(!Int64.TryParse(parts[8],System.Globalization.NumberStyles.None,
                       System.Globalization.CultureInfo.InvariantCulture,out long size) || parts[9].Length!=64 ||
                   !Regex.IsMatch(parts[9],@"\A[0-9A-Fa-f]{64}\z",RegexOptions.CultureInvariant))return null;
                var latest=WindowsGitHubOffer.FetchAsync(actualInstalledVersion,cancel).GetAwaiter().GetResult();
                if(latest is null || cancel.IsCancellationRequested || latest.Version.ToString(3)!=parts[7] ||
                   latest.Bytes!=size || !CryptographicOperations.FixedTimeEquals(latest.Digest,Convert.FromHexString(parts[9])))return null;
                offer=new ManagedInstallerAuthority.Offer(latest.Version,latest.Bytes,latest.Digest);
            } else {
                envelope=Convert.FromBase64String(parts[7]);
                if(Convert.ToBase64String(envelope)!=parts[7] || feed is null)return null;
                offer=ManagedInstallerAuthority.Check(envelope,publisherSpki,feed,actualInstalledVersion);
                if(offer is null)return null;
            }
            var proposal=new Closure(registeredOwner,parts[1],qt,qtBirth,offer,envelope);
            if(preAck is not null && !preAck(proposal))return null;
            // Keep the verified producer alive until the exact consumer has captured
            // and independently checked the offer. Then let it release the image.
            using(var output=Console.OpenStandardOutput()){
                var response=Encoding.ASCII.GetBytes((github?"WITHER_SETUP_APPLY_GITHUB_ACK_V1 ":resume?"WITHER_SETUP_RESUME_ACK_V1 ":"WITHER_SETUP_APPLY_ACK_V1 ")+parts[1]+" "+registeredOwner+"\n");
                output.Write(response);output.Flush();
            }
            if(WaitForSingleObject(bootstrap,15000)!=0 ||
               !GetExitCodeProcess(bootstrap,out uint exit) || exit!=0)return null;
            return proposal;
        } catch(Exception e) when(e is IOException or UnauthorizedAccessException or FormatException or CryptographicException or AggregateException or HttpRequestException or OperationCanceledException) {
            return null;
        }
    }
    // This role is distinct from APPLY. Its caller must already pin the
    // current registered EXE and the exact staged Setup authenticated by a
    // durable local transaction, not an offer rediscovered on the Internet.
    internal static bool VerifyGitHubRecoveryFromInheritedPipe(string bridge,string owner,byte[] expectedImage,
        string transaction,Func<bool> recheckBeforeAck)
    {
        if(!OperatingSystem.IsWindows()||!ExactOwner(owner)||!ExactOwner(transaction)||
           expectedImage.Length!=32||!Path.IsPathFullyQualified(bridge))return false;
        using var identity=WindowsIdentity.GetCurrent();
        if(identity.User is null||new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator))return false;
        var source=GetStdHandle(-10);var result=GetStdHandle(-11);
        if(GetFileType(source)!=3||GetFileType(result)!=3||!GetNamedPipeServerProcessId(source,out uint pid)||
           !GetNamedPipeServerProcessId(result,out uint responsePeer)||pid==0||pid==Environment.ProcessId||pid!=responsePeer)return false;
        using var parent=OpenProcess(0x00101000,false,pid);
        if(parent.IsInvalid||WaitForSingleObject(parent,0)!=258||!GetProcessTimes(parent,out var born,out _,out _,out _))return false;
        var path=new StringBuilder(32768);int length=path.Capacity;
        if(!QueryImage(parent,0,path,ref length)||!string.Equals(path.ToString(),bridge,StringComparison.OrdinalIgnoreCase))return false;
        try {
            SetupEngine.RejectLinks(bridge);
            using(var exact=File.Open(bridge,FileMode.Open,FileAccess.Read,FileShare.Read)){
                if(!CryptographicOperations.FixedTimeEquals(SHA256.HashData(exact),expectedImage))return false;
            }
            using var reader=Console.OpenStandardInput();
            var line=Task.Run(()=>ReadFrame(reader));
            if(!line.Wait(5000)||line.Result is not string wire)return false;
            var p=wire.Split(' ');
            if(p.Length!=6||p[0]!="WITHER_SETUP_RECOVER_GITHUB_V1"||p[1]!=owner||p[2]!=transaction||!Nonce(p[3])||
               !uint.TryParse(p[4],out uint namedPid)||namedPid!=pid||!long.TryParse(p[5],out long namedBirth)||
               namedBirth!=Time(born)||!recheckBeforeAck())return false;
            using(var output=Console.OpenStandardOutput()){
                output.Write(Encoding.ASCII.GetBytes("WITHER_SETUP_RECOVER_GITHUB_ACK_V1 "+owner+" "+transaction+" "+p[3]+"\n"));
                output.Flush();
            }
            return WaitForSingleObject(parent,15000)==0&&GetExitCodeProcess(parent,out uint code)&&code==0;
        } catch(Exception e) when(e is IOException or UnauthorizedAccessException or CryptographicException or AggregateException){
            return false;
        }
    }

    static string? ReadFrame(Stream s) {
        const int max=90000;
        var frame=new StringBuilder();
        while(frame.Length<max) {
            int c=s.ReadByte();
            if(c=='\n')return frame.ToString();
            if(c=='\r')return s.ReadByte()=='\n'?frame.ToString():null;
            if(c<32 || c>126)return null;
            frame.Append((char)c);
        }
        return null;
    }
}

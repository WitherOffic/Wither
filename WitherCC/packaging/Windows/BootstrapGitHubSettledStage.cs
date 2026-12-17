using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32.SafeHandles;

internal static partial class RetailInstalledStartupProvider
{
    [DllImport("kernel32.dll",SetLastError=true)]
    static extern bool SetFileInformationByHandle(SafeFileHandle file,int kind,IntPtr data,uint size);

    // Move, never delete, a settled installer as the exact opened file. The
    // caller already keeps the lifecycle mutex, owner/policy and directory pins.
    static bool ArchiveSettledGitHubMedia(string home,string handoff,string owner,string activeSha,string current)
    {
        if(IntPtr.Size!=8)return false;
        string stage=Path.Combine(handoff,"WitherInstaller.exe");
        if(!File.Exists(stage))return Absent(stage);
        try {
            // Request DELETE for handle-relative rename, and disallow sharing
            // for write/delete so a never-signed unrelated file cannot race.
            using(var watched=OpenExact(stage,0x80010000,1,IntPtr.Zero,3,0x00200000,IntPtr.Zero)) {
                Identity stat;
                if(watched.IsInvalid||!GetFileInformationByHandle(watched,out stat)||(stat.Attr&0x410)!=0||stat.Links!=1)return false;
                string sha; using(var stream=new FileStream(watched,FileAccess.Read)) using(var hash=SHA256.Create()) {
                    sha=Hex(hash.ComputeHash(stream));
                    string settled=null;
                    var scan=Directory.EnumerateDirectories(home,".wither-bridge-*",SearchOption.TopDirectoryOnly).Take(257).ToArray();
                    if(scan.Length>256)return false;
                    foreach(var h in scan){
                        var leaf=Path.GetFileName(h);
                        var m=Regex.Match(leaf,@"\A\.wither-bridge-(booted|restored)-([a-f0-9]{32})\z");
                        if(!m.Success)continue;
                        var held=new List<IDisposable>();
                        try {
                            PinChain(h,held);
                            var file=ReadOrdinary(Path.Combine(h,"supervision-resume.dpapi"),held);
                            var plain=ProtectedData.Unprotect(ReadBounded(file,8192),Encoding.ASCII.GetBytes(
                                "Wither supervised GitHub restart v1"),DataProtectionScope.CurrentUser);
                            var note=new System.Web.Script.Serialization.JavaScriptSerializer().Deserialize<Dictionary<string,object>>(Utf8.GetString(plain));
                            var pending=note["Pending"] as Dictionary<string,object>;
                            var prior=m.Groups[1].Value=="restored";
                            if(pending==null||note["Schema"].ToString()!="1"||!object.Equals(note["SetupSha256"],sha)||
                               !object.Equals(pending["Transaction"],m.Groups[2].Value)||!object.Equals(pending["Owner"],owner)||
                               !object.Equals(pending["Target"],Path.Combine(home,"Wither.exe"))||
                               !object.Equals(pending[prior?"Before":"After"],activeSha)||
                               !object.Equals(pending[prior?"BeforeVersion":"AfterVersion"],current))continue;
                            if(settled!=null)return false;
                            settled=m.Groups[2].Value;
                        } catch(Exception e) {
                            if(!(e is IOException||e is UnauthorizedAccessException||e is CryptographicException||
                                 e is ArgumentException||e is InvalidOperationException||e is KeyNotFoundException))throw;
                        } finally {for(int i=held.Count-1;i>=0;--i)held[i].Dispose();}
                    }
                    if(settled==null)return false;
                    var preserve=Path.Combine(handoff,"settled-"+settled+".installer");
                    if(!Absent(preserve))return false;
                    // FILE_RENAME_INFO (x64): Flags 0, RootDirectory 8,
                    // FileNameLength 16, WCHAR FileName 20. Replace=false.
                    byte[] name=Encoding.Unicode.GetBytes(@"\\?\"+preserve);
                    int count=20+name.Length+2;
                    IntPtr data=Marshal.AllocHGlobal(count);
                    try {
                        for(int z=0;z<count;z++)Marshal.WriteByte(data,z,0);
                        Marshal.WriteInt32(data,16,name.Length);
                        Marshal.Copy(name,0,IntPtr.Add(data,20),name.Length);
                        return SetFileInformationByHandle(watched,3,data,(uint)count);
                    } finally {Marshal.FreeHGlobal(data);}
                }
            }
        }catch(Exception e) {
            if(e is IOException||e is UnauthorizedAccessException||e is System.ComponentModel.Win32Exception)return false;
            throw;
        }
    }
}

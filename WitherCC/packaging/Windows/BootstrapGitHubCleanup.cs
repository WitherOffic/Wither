using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32.SafeHandles;
using System.Web.Script.Serialization;

internal static partial class RetailInstalledStartupProvider
{
    // Normal startup only, under the verified registered owner, lifecycle
    // mutex and directory pins. No deletion in live Setup, rollback or rescue.
    static void PruneBootedGitHubArtifacts(string home,string handoff,string local,string owner,string activeSha,string current) {
        try{
            if(!Absent(Path.Combine(home,".wither-bridge-switch-v1")))return;
            var recent=Directory.EnumerateDirectories(home,".wither-bridge-booted-*",SearchOption.TopDirectoryOnly).Take(257).ToArray();
            if(recent.Length>256)return;
            foreach(var history in recent){
                var tx=Path.GetFileName(history).Substring(".wither-bridge-booted-".Length);
                if(!Regex.IsMatch(tx,@"\A[a-f0-9]{32}\z"))continue;
                var held=new List<IDisposable>();
                try {
                    PinChain(history,held);
                    var path=Path.Combine(home,"Wither.exe");
                    var intent=CleanupNote(Path.Combine(history,"supervision-resume.dpapi"),"Wither supervised GitHub restart v1",held);
                    var pending=intent["Pending"] as Dictionary<string,object>;
                    var outcome=CleanupNote(Path.Combine(history,"candidate-probe-result.dpapi"),"Wither GitHub supervised boot outcome v1",held);
                    var challenge=outcome["Challenge"] as string;
                    var claim=Utf8.GetString(ReadBounded(ReadOrdinary(Path.Combine(history,"candidate-probe-started"),held),128));
                    if(challenge==null||!Regex.IsMatch(challenge,@"\A[a-f0-9]{32}\z")||claim!=tx+" "+challenge||
                       Convert.ToInt64(outcome["Pid"])<=0||Convert.ToInt64(outcome["Birth"])<=0)continue;
                    if(pending==null||!object.Equals(intent["Schema"],1)||!object.Equals(pending["Owner"],owner)||
                       !object.Equals(pending["Transaction"],tx)||!object.Equals(pending["Target"],path)||
                       !object.Equals(pending["AfterVersion"],current)||!object.Equals(pending["After"],activeSha)||
                       !object.Equals(outcome["Schema"],1)||!object.Equals(outcome["Transaction"],tx)||
                       !object.Equals(outcome["Result"],"FirstFrame")||!object.Equals(outcome["Restoring"],false)||
                       !object.Equals(outcome["ImageSha256"],activeSha))continue;
                    var old=pending["Before"] as string;
                    var oldVersion=pending["BeforeVersion"] as string;
                    var installer=intent["SetupSha256"] as string;
                    Version vOld,vCurrent;
                    if(old==null||installer==null||!HashText.IsMatch(old)||!HashText.IsMatch(installer)||
                       oldVersion==null||!VersionText.IsMatch(oldVersion)||
                       !Version.TryParse(oldVersion,out vOld)||!Version.TryParse(current,out vCurrent)||
                       vOld>=vCurrent||old==activeSha)continue;
                    var backup=Path.Combine(history,"previous-bridge.exe");
                    if(!File.Exists(backup))continue; // clean already or missing; never infer runtime paths
                    var archived=ReadOrdinary(backup,held);
                    if(archived.Length<1024||archived.Length>256L*1024*1024)continue;
                    byte[] image;
                    using(var digest=SHA256.Create()){
                        if(Hex(digest.ComputeHash(archived))!=old)continue;
                        archived.Position=0;
                        image=new byte[(int)archived.Length];int done=0,x;
                        while(done<image.Length&&(x=archived.Read(image,done,image.Length-done))>0)done+=x;
                        if(done!=image.Length)continue;
                    }
                    // Reflection-only resource reader: no execution or loading of old code.
                    var donor=Assembly.ReflectionOnlyLoad(image);
                    string bundle;
                    using(var hint=donor.GetManifestResourceStream("bundle.sha256")){
                        if(hint==null||hint.Length<64||hint.Length>75)continue;
                        using(var sr=new StreamReader(hint,Encoding.ASCII,false))bundle=sr.ReadToEnd().Trim();
                    }
                    if(!HashText.IsMatch(bundle))continue;
                    var runtime=Path.Combine(local,"Wither","QtRuntime",oldVersion+"-"+bundle);
                    if(!PreviousQtStopped(runtime))continue;
                    // Leave all artifacts until any same-name staged Setup is closed.
                    if(!DeleteExactCleanupFile(Path.Combine(handoff,"WitherInstaller.exe"),installer,512L*1024*1024)||
                       !DeleteExactCleanupFile(Path.Combine(handoff,"settled-"+tx+".installer"),installer,512L*1024*1024))continue;
                    if(!Absent(runtime)){
                        if(!Directory.Exists(runtime))continue;
                        using(var zip=donor.GetManifestResourceStream("bundle.zip")){
                            if(zip==null||zip.Length>256L*1024*1024||!CleanExactPreviousRuntime(runtime,zip,bundle))continue;
                        }
                    }
                    // The backup remains the source of the old bundle inventory
                    // until every approved old runtime file could be removed.
                    archived.Dispose();
                    DeleteExactCleanupFile(backup,old,256L*1024*1024);
                }catch(Exception ex){
                    if(!(ex is IOException||ex is UnauthorizedAccessException||ex is CryptographicException||
                         ex is BadImageFormatException||ex is ArgumentException||ex is InvalidOperationException||
                         ex is KeyNotFoundException||ex is FormatException||ex is OverflowException||ex is System.ComponentModel.Win32Exception||
                         ex is System.Security.SecurityException||ex is NotSupportedException))throw;
                }finally{for(var i=held.Count-1;i>=0;i--)held[i].Dispose();}
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}
    }

    static Dictionary<string,object> CleanupNote(string path,string purpose,List<IDisposable> held) {
        var encrypted=ReadBounded(ReadOrdinary(path,held),8192);
        var plain=ProtectedData.Unprotect(encrypted,Encoding.ASCII.GetBytes(purpose),DataProtectionScope.CurrentUser);
        return new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(Utf8.GetString(plain));
    }

    static bool PreviousQtStopped(string runtime) {
        foreach(var process in Process.GetProcessesByName("Wither"))using(process){
            try {
                if(process.HasExited)continue;
                var executable=process.MainModule;
                if(executable==null||executable.FileName.StartsWith(runtime+"\\",StringComparison.OrdinalIgnoreCase))return false;
            }catch(InvalidOperationException){return false;}
            catch(System.ComponentModel.Win32Exception){return false;}
        }
        return true;
    }

    static SafeFileHandle OpenCleanupLeaf(string path,bool directory) {
        uint access=0x00010000u|(directory?0x80u:0x80000000u);
        var handle=OpenExact(path,access,1,IntPtr.Zero,3,(directory?0x02000000u:0u)|0x00200000u,IntPtr.Zero);
        Identity actual;
        if(handle.IsInvalid||!GetFileInformationByHandle(handle,out actual)||(actual.Attr&0x400)!=0||
           ((actual.Attr&0x10)!=0)!=directory||(!directory&&actual.Links!=1)){handle.Dispose();return null;}
        return handle;
    }
    static bool DisposeVerifiedLeaf(SafeFileHandle handle) {
        var flag=Marshal.AllocHGlobal(4);
        try{Marshal.WriteInt32(flag,1);return SetFileInformationByHandle(handle,4,flag,4);}
        finally{Marshal.FreeHGlobal(flag);}
    }
    static bool DeleteExactCleanupFile(string path,string expected,long bound) {
        if(!File.Exists(path))return Absent(path);
        using(var handle=OpenCleanupLeaf(path,false)){
            if(handle==null)return false;
            using(var contents=new FileStream(handle,FileAccess.Read))using(var sha=SHA256.Create()){
                return contents.Length<=bound&&Hex(sha.ComputeHash(contents))==expected&&DisposeVerifiedLeaf(handle);
            }
        }
    }

    static bool CleanExactPreviousRuntime(string root,Stream bytes,string bundle) {
        using(var digest=SHA256.Create())if(!bytes.CanSeek||Hex(digest.ComputeHash(bytes))!=bundle)return false;
        bytes.Position=0;
        var names=new Dictionary<string,ZipArchiveEntry>(StringComparer.OrdinalIgnoreCase);
        var directories=new HashSet<string>(StringComparer.OrdinalIgnoreCase){root};
        var held=new List<IDisposable>();
        var opened=new List<FileStream>();
        try {
            PinChain(root,held);
            using(var manifest=new ZipArchive(bytes,ZipArchiveMode.Read,true)) {
                if(manifest.Entries.Count<1||manifest.Entries.Count>4096)return false;
                long total=0;
                foreach(var entry in manifest.Entries){
                    var n=entry.FullName.TrimEnd('/');
                    if(n.Length<1||n.Length>220||n.Contains("\\")||!n.Split('/').All(x=>Regex.IsMatch(x,@"\A[A-Za-z0-9_@+ .()-]+\z")&&x!="."&&x!=".."&&!x.EndsWith(".")&&!x.EndsWith(" ")))return false;
                    var path=Path.Combine(root,n.Replace('/','\\'));
                    var directory=entry.FullName.EndsWith("/",StringComparison.Ordinal);
                    if(!directory){
                        if(entry.Length>256L*1024*1024||names.ContainsKey(path)||(total+=entry.Length)>1024L*1024*1024)return false;
                        names.Add(path,entry);
                    }
                    for(var parent=directory?path:Path.GetDirectoryName(path);parent!=null&&parent!=root;parent=Path.GetDirectoryName(parent))directories.Add(parent);
                }
                var mark=Path.Combine(root,".wither-qt-preview");
                if(names.ContainsKey(mark))return false;
                // Walk only known directories (no recursive traversal of unknown paths).
                var walk=new Queue<string>();walk.Enqueue(root);
                int count=0;
                while(walk.Count>0){
                    var here=walk.Dequeue();
                    foreach(var path in Directory.EnumerateFileSystemEntries(here)){
                        if(++count>4096)return false;
                        if(Directory.Exists(path)){
                            if(!directories.Contains(path))return false;
                            held.Add(Pin(path,true));walk.Enqueue(path);
                            continue;
                        }
                        ZipArchiveEntry entry;
                        if(path!=mark&&!names.TryGetValue(path,out entry))return false;
                        var handle=OpenCleanupLeaf(path,false);
                        if(handle==null)return false;
                        var file=new FileStream(handle,FileAccess.Read);
                        opened.Add(file);
                        using(var hash=SHA256.Create()){
                            var actual=hash.ComputeHash(file);
                            if(path==mark){
                                var marker=Encoding.ASCII.GetBytes("Wither Qt preview runtime v1");
                                if(file.Length!=marker.Length||!actual.SequenceEqual(hash.ComputeHash(marker)))return false;
                            }else{
                                entry=names[path];
                                if(file.Length!=entry.Length)return false;
                                using(var expected=entry.Open())if(!actual.SequenceEqual(hash.ComputeHash(expected)))return false;
                            }
                        }
                    }
                }
                if(!PreviousQtStopped(root))return false;
                // Windows deletion is handle-relative. On a partial I/O failure
                // the archived verified Bootstrap is retained for remaining files.
                foreach(var stream in opened)if(!DisposeVerifiedLeaf(stream.SafeFileHandle))return false;
                return true; // empty directories are harmless; never recursively delete them.
            }
        }finally{
            for(int i=opened.Count-1;i>=0;i--)opened[i].Dispose();
            for(int i=held.Count-1;i>=0;i--)held[i].Dispose();
        }
    }
}

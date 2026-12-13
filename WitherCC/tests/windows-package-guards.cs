// Compile as the test entry point alongside Bootstrap.cs. Embedded files are inert bytes.
using System;
using System.IO;
using System.IO.Compression;
using System.Linq;

internal static class PackageGuardTests {
    static int checks;
    static void Check(bool ok,string name) {
        if(!ok) throw new Exception(name);
        Console.WriteLine("PASS "+name);
        ++checks;
    }
    static void Refused(Action work,string name) {
        try { work(); }
        catch(InvalidDataException) { Check(true,name); return; }
        catch(IOException) { Check(true,name); return; }
        throw new Exception("Expected refusal: "+name);
    }
    public static int Main(string[] args) {
        var root=Path.Combine(Path.GetTempPath(),"Wither-guards-"+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try {
            var runtime=Path.Combine(root,"fixture");
            Bootstrap.EnsureRuntime(runtime);
            Bootstrap.EnsureRuntime(runtime);
            var file=Path.Combine(runtime,"bin","Qt6Core.dll");
            var data=File.ReadAllBytes(file);
            Check(data.Length>0,"new and reused cache");
            var changed=(byte[])data.Clone();
            changed[0]^=1;
            File.WriteAllBytes(file,changed);
            Refused(()=>Bootstrap.EnsureRuntime(runtime),"changed same-size cached file");
            Check(File.ReadAllBytes(file).SequenceEqual(changed),"refusal leaves file untouched");
            File.WriteAllBytes(file,data);
            var note=Path.Combine(runtime,"note.txt");
            File.WriteAllText(note,"keep");
            Refused(()=>Bootstrap.EnsureRuntime(runtime),"unexpected cached file");
            Check(File.ReadAllText(note)=="keep","unrecognized file retained");
            File.Delete(note);
            File.Delete(file);
            Refused(()=>Bootstrap.EnsureRuntime(runtime),"missing cached file");
            File.WriteAllBytes(file,data);
            Bootstrap.EnsureRuntime(runtime);
            Check(true,"normal cache after fixture reset");
            Refused(()=>Bootstrap.SafeDestination(root,"bin/CON.txt"),"reserved name");
            Refused(()=>Bootstrap.SafeDestination(root,"bin//"),"empty name");
            Refused(()=>Bootstrap.SafeDestination(root,"bin/thing."),"ambiguous dot");
            using(var output=new MemoryStream()) {
                Refused(()=>Bootstrap.CopyExact(new MemoryStream(data),output,data.Length-1),"extra byte");
                Check(output.Length==data.Length-1,"write stays within declaration");
            }
            Refused(()=>Bootstrap.CopyExact(new MemoryStream(data),Stream.Null,data.Length+1),"short stream");
            Console.WriteLine(checks+" package checks passed.");
            return 0;
        } finally { Directory.Delete(root,true); }
    }
}

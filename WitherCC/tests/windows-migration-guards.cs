using WitherSetup;

var checks = 0;
void Check(bool ok, string name) {
    if (!ok) throw new Exception(name);
    Console.WriteLine("PASS " + name);
    ++checks;
}
void Refuse<T>(Action action, string name) where T : Exception {
    try { action(); }
    catch (T) { Check(true, name); return; }
    throw new Exception("Expected refusal: " + name);
}
var root = Directory.CreateTempSubdirectory("Wither-migration-");
try {
    string DirectoryAt(string name) => root.CreateSubdirectory(name).FullName;
    var input = DirectoryAt("source");
    var output = DirectoryAt("copy");
    var expected = new[] { "world/level.dat", "Config/options.txt", "servers/folder/file.bin", "config-like/Sessions/normal.txt" };
    var skip = new[] { "Cache/file", "rUnTimes/file", "Sessions/file", "Config/SESSIONS/file", "Config/Manager.lock",
        "world/Session.lock", "Session-record.json", "other/SESSION.request", "microsoft-session.bin", "active-java-run.v1.bin" };
    foreach (var name in expected.Concat(skip)) {
        var path = Path.Combine(input,name);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, name);
    }
    var samples = new List<double>();
    SetupEngine.CopyData(input,output,CancellationToken.None,samples.Add);
    Check(expected.All(n => File.ReadAllText(Path.Combine(output,n)) == n), "configs, ordinary files and world retained");
    Check(skip.All(n => !File.Exists(Path.Combine(output,n))), "session and cache exclusions ignore case");
    Check(samples.Last() == 1 && samples.SequenceEqual(samples.Order()), "monotone progress");
    Refuse<IOException>(() => SetupEngine.CopyData(input,output,CancellationToken.None,_=>{}), "no merge");
    Refuse<IOException>(() => SetupEngine.CopyData(input,input,CancellationToken.None,_=>{}), "no overlap");
    using var cancel = new CancellationTokenSource();
    Refuse<OperationCanceledException>(() => SetupEngine.CopyData(input,DirectoryAt("cancel"),cancel.Token,_=>cancel.Cancel()), "cancel before handoff");
    Check(expected.Concat(skip).All(n => File.ReadAllText(Path.Combine(input,n)) == n), "source unchanged");
    var check = Path.Combine(root.FullName,"payload");
    var bytes = "inert fixture bytes"u8.ToArray();
    var sha = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(bytes));
    SetupPayload.WriteVerified(new MemoryStream(bytes),check,sha);
    Check(File.ReadAllBytes(check).SequenceEqual(bytes), "verified payload");
    Refuse<IOException>(() => SetupPayload.WriteVerified(new MemoryStream(bytes),check,sha), "no overwrite");
    Refuse<IOException>(() => SetupPayload.WriteVerified(new MemoryStream(bytes),check+"-wrong",new string('0',64)), "payload hash mismatch");
    Console.WriteLine($"{checks} setup checks passed.");
} finally {
    root.Delete(recursive:true);
}

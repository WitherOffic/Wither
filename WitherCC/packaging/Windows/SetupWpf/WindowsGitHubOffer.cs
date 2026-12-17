using System.IO;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

internal static class WindowsGitHubOffer
{
    internal const string Latest = "https://api.github.com/repos/WitherOffic/Wither/releases/latest";
    const string Name = "WitherInstaller.exe";
    const int JsonLimit = 1024 * 1024;
    internal sealed record Offer(Version Version,long Bytes,byte[] Digest);
    internal static async Task<Offer?> FetchAsync(Version current,CancellationToken cancel)
    {
        using var c = new HttpClient(new HttpClientHandler { AllowAutoRedirect=false,
            AutomaticDecompression=DecompressionMethods.None,UseCookies=false },true) { Timeout=TimeSpan.FromSeconds(15) };
        using var request=new HttpRequestMessage(HttpMethod.Get,Latest);
        request.Headers.UserAgent.ParseAdd("Wither-Update/1.0");
        request.Headers.Accept.ParseAdd("application/vnd.github+json");
        using var response=await c.SendAsync(request,HttpCompletionOption.ResponseHeadersRead,cancel);
        if(response.StatusCode!=HttpStatusCode.OK || response.Content.Headers.ContentLength>JsonLimit ||
            response.Content.Headers.ContentEncoding.Count!=0 || response.RequestMessage?.RequestUri?.AbsoluteUri!=Latest) return null;
        using var source=await response.Content.ReadAsStreamAsync(cancel);
        using var content=new MemoryStream();
        var bytes=new byte[32768];
        while(true){
            int n=await source.ReadAsync(bytes,cancel);
            if(n==0)break;
            if(content.Length+n>JsonLimit)return null;
            content.Write(bytes,0,n);
        }
        return Parse(content.ToArray(),current);
    }
    internal static Offer? Parse(ReadOnlyMemory<byte> bytes,Version current)
    {
        if(bytes.Length==0 || bytes.Length>JsonLimit)return null;
        try {
            using var doc=JsonDocument.Parse(bytes,new JsonDocumentOptions{MaxDepth=20});
            var rel=Unique(doc.RootElement);
            if(rel is null || !Try(rel,"draft",JsonValueKind.False) || !Try(rel,"prerelease",JsonValueKind.False)
                || !rel.TryGetValue("tag_name",out var tv) || tv.ValueKind!=JsonValueKind.String
                || !rel.TryGetValue("assets",out var assets) || assets.ValueKind!=JsonValueKind.Array)return null;
            var tag=tv.GetString()!;
            if(!Regex.IsMatch(tag,@"\Av(0|[1-9][0-9]{0,3})(\.(0|[1-9][0-9]{0,3})){2}\z",
                    RegexOptions.CultureInvariant) || !Version.TryParse(tag[1..],out var ver) || ver<=current)return null;
            Offer? found=null;
            foreach(var asset in assets.EnumerateArray()){
                var row=Unique(asset);
                if(row is null)return null;
                if(!Text(row,"name",Name)){
                    if(row.TryGetValue("name",out var near) && near.ValueKind==JsonValueKind.String &&
                       String.Equals(near.GetString(),Name,StringComparison.OrdinalIgnoreCase))return null;
                    continue;
                }
                if(found is not null || !Text(row,"state","uploaded") ||
                   !Text(row,"browser_download_url","https://github.com/WitherOffic/Wither/releases/download/"+tag+"/"+Name)
                   || !row.TryGetValue("size",out var size) || !size.TryGetInt64(out long n) || n<=0 || n>512L*1024*1024
                   || !row.TryGetValue("digest",out var d) || d.ValueKind!=JsonValueKind.String)return null;
                var hash=d.GetString()!;
                if(!Regex.IsMatch(hash,@"\Asha256:[0-9a-fA-F]{64}\z",RegexOptions.CultureInvariant))return null;
                found=new Offer(ver,n,Convert.FromHexString(hash[7..]));
            }
            return found;
        }catch(JsonException){return null;}catch(InvalidOperationException){return null;}
    }
    static bool Try(Dictionary<string,JsonElement> r,string k,JsonValueKind v)=>r.TryGetValue(k,out var e)&&e.ValueKind==v;
    static bool Text(Dictionary<string,JsonElement> r,string k,string v)=>r.TryGetValue(k,out var e)&&e.ValueKind==JsonValueKind.String&&e.GetString()==v;
    static Dictionary<string,JsonElement>? Unique(JsonElement e){
        if(e.ValueKind!=JsonValueKind.Object)return null;
        var r=new Dictionary<string,JsonElement>(StringComparer.Ordinal);
        foreach(var p in e.EnumerateObject())if(!r.TryAdd(p.Name,p.Value))return null;
        return r;
    }
    // Called only with the held media file from the already authenticated and scoped installer session.
    // Origin, strict newer version, exact official asset and digest come independently from GitHub.
    // This method never opens/registers installation paths, and its result is not execution authority.
    internal static bool MatchesHeldMedia(FileStream exactMedia,Offer approved)
    {
        if(exactMedia.CanWrite || !exactMedia.CanSeek || approved.Digest.Length!=32 || exactMedia.Length!=approved.Bytes)return false;
        exactMedia.Position=0;
        try {return CryptographicOperations.FixedTimeEquals(SHA256.HashData(exactMedia),approved.Digest);}
        finally {exactMedia.Position=0;}
    }
}
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Runtime.Serialization.Json;
using System.Text;
using System.Text.RegularExpressions;
using System.Xml;
using System.Xml.Linq;

internal static class BootstrapGitHubLatest {
    const string Canonical="https://api.github.com/repos/WitherOffic/Wither/releases/latest";
    const string ReleasePrefix="https://github.com/WitherOffic/Wither/releases/";
    const string Asset="WitherInstaller.exe";
    const int MaxMetadata=1024*1024;
    static readonly Regex SemVer=new Regex(@"\A(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\z",RegexOptions.CultureInvariant);
    static readonly Regex Digest=new Regex(@"\Asha256:[A-Fa-f0-9]{64}\z",RegexOptions.CultureInvariant);

    internal static BootstrapInstallerAuthority.Release Fetch(string installed) {
        try {
            var request=(HttpWebRequest)WebRequest.Create(Canonical);
            request.Method="GET";
            request.AllowAutoRedirect=false;
            request.Timeout=8000;
            request.ReadWriteTimeout=6000;
            request.Accept="application/vnd.github+json";
            request.UserAgent="Wither-Windows-Installed-Update";
            request.Headers.Add("X-GitHub-Api-Version","2022-11-28");
            using(var response=(HttpWebResponse)request.GetResponse()) {
                if(response.StatusCode!=HttpStatusCode.OK || response.ResponseUri.AbsoluteUri!=Canonical ||
                   response.ContentLength>MaxMetadata || response.ContentType==null ||
                   !response.ContentType.Split(';')[0].Trim().Equals("application/json",StringComparison.OrdinalIgnoreCase))return null;
                using(var stream=response.GetResponseStream()) using(var bytes=new MemoryStream()) {
                    var buffer=new byte[16384];
                    var started=System.Diagnostics.Stopwatch.StartNew();
                    int count;
                    while((count=stream.Read(buffer,0,buffer.Length))>0) {
                        if(bytes.Length+count>MaxMetadata || started.ElapsedMilliseconds>9000)return null;
                        bytes.Write(buffer,0,count);
                    }
                    return Parse(bytes.ToArray(),installed);
                }
            }
        } catch(WebException){return null;} catch(IOException){return null;}
    }
    static string Kind(XElement node){return (string)node.Attribute("type");}
    static Dictionary<string,XElement> Object(XElement node) {
        if(node==null || Kind(node)!="object")throw new InvalidDataException("Expected GitHub JSON object.");
        var fields=new Dictionary<string,XElement>(StringComparer.Ordinal);
        foreach(var element in node.Elements()){
            // JsonReaderWriterFactory represents otherwise invalid XML element names by item/name.
            XAttribute escaped=element.Attribute("item");
            string name=escaped==null?element.Name.LocalName:escaped.Value;
            if(fields.ContainsKey(name))throw new InvalidDataException("Duplicate GitHub JSON field.");
            fields.Add(name,element);
        }
        return fields;
    }
    static string Value(Dictionary<string,XElement> obj,string name,string kind) {
        XElement node;
        if(!obj.TryGetValue(name,out node) || Kind(node)!=kind || node.HasElements)throw new InvalidDataException("Unexpected GitHub JSON field.");
        return node.Value;
    }
    internal static BootstrapInstallerAuthority.Release Parse(byte[] bytes,string installed) {
        if(bytes==null||bytes.Length==0||bytes.Length>MaxMetadata||installed==null||!SemVer.IsMatch(installed))return null;
        try {
            var quota=new XmlDictionaryReaderQuotas{MaxDepth=20,MaxStringContentLength=256*1024,MaxArrayLength=4096,MaxBytesPerRead=16384,MaxNameTableCharCount=16384};
            using(var reader=JsonReaderWriterFactory.CreateJsonReader(bytes,quota)) {
                var response=Object(XDocument.Load(reader).Root);
                if(Value(response,"draft","boolean")!="false" || Value(response,"prerelease","boolean")!="false")return null;
                var tag=Value(response,"tag_name","string");
                string latest=tag.Length>0&&tag[0]=='v'?tag.Substring(1):null;
                if(latest==null || !SemVer.IsMatch(latest) || Version.Parse(latest)<=Version.Parse(installed) ||
                   Value(response,"html_url","string")!=ReleasePrefix+"tag/"+tag)return null;
                XElement assets;
                if(!response.TryGetValue("assets",out assets) || Kind(assets)!="array")return null;
                BootstrapInstallerAuthority.Release selected=null;
                int entries=0;
                foreach(var item in assets.Elements()){
                    if(++entries>512)return null;
                    var asset=Object(item);
                    var name=Value(asset,"name","string");
                    if(!name.Equals(Asset,StringComparison.OrdinalIgnoreCase))continue;
                    if(selected!=null||name!=Asset||Value(asset,"state","string")!="uploaded" ||
                       Value(asset,"browser_download_url","string")!=ReleasePrefix+"download/"+tag+"/"+Asset)return null;
                    long size;var check=Value(asset,"digest","string");
                    if(!Digest.IsMatch(check) ||
                       !long.TryParse(Value(asset,"size","number"),NumberStyles.None,CultureInfo.InvariantCulture,out size) ||
                       size<1 || size>512L*1024*1024)return null;
                    selected=new BootstrapInstallerAuthority.Release(latest,check.Substring(7).ToUpperInvariant(),size);
                }
                return selected;
            }
        } catch(Exception e) {
            if(e is InvalidDataException || e is XmlException || e is FormatException || e is ArgumentException || e is InvalidOperationException)return null;
            throw;
        }
    }
}

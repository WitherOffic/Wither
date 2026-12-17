"""Opt-in Linux full-bundle restart proof, isolated profile and no IP sockets."""
import base64, ctypes as C, errno, hashlib, json, os, signal, socket, subprocess, tempfile, time, sys
from pathlib import Path
src=Path(sys.argv[1]).resolve(strict=True)
old=Path(sys.argv[2]).resolve(strict=True)
version=sys.argv[3]
lib=C.CDLL('libseccomp.so.2',use_errno=True)
lib.seccomp_init.argtypes=[C.c_uint32];lib.seccomp_init.restype=C.c_void_p
lib.seccomp_syscall_resolve_name.argtypes=[C.c_char_p];lib.seccomp_syscall_resolve_name.restype=C.c_int
class Cmp(C.Structure):
    _fields_=[('arg',C.c_uint),('op',C.c_uint),('a',C.c_uint64),('b',C.c_uint64)]
lib.seccomp_rule_add_array.argtypes=[C.c_void_p,C.c_uint32,C.c_int,C.c_uint,C.POINTER(Cmp)]
lib.seccomp_load.argtypes=[C.c_void_p];lib.seccomp_release.argtypes=[C.c_void_p]
def isolate():
    ctx=lib.seccomp_init(0x7fff0000)
    if not ctx: os._exit(126)
    nr=lib.seccomp_syscall_resolve_name(b'socket')
    if nr<0: os._exit(126)
    for family in (socket.AF_INET,socket.AF_INET6):
        cmp=Cmp(0,4,family,0)
        if lib.seccomp_rule_add_array(ctx,0x00050000 | errno.EACCES,nr,1,C.byref(cmp)):os._exit(126)
    if lib.seccomp_load(ctx):os._exit(126)
    lib.seccomp_release(ctx)
with tempfile.TemporaryDirectory(prefix="wither-full-runtime-update-") as name:
    h=Path(name).resolve(); install=h/"Wither portable"; (install/"bin").mkdir(parents=True)
    profile=h/"isolated profile";profile.mkdir();tmp=h/"tmp";tmp.mkdir(); run=h/"run";run.mkdir(mode=0o700)
    exe=install/"bin/Wither";exe.write_bytes(old.read_bytes());exe.chmod(0o700)
    profileSentinel=profile/"saved-game-sentinel";profileSentinel.write_bytes(b"untouched")
    marker=install/"WitherPortableLinux.version";marker.write_text("WitherCC.LinuxPortable.v1\n0.40.0\n")
    key=h/"key";pub=h/"pub"
    subprocess.run(["openssl","ecparam","-name","prime256v1","-genkey","-noout","-out",key],check=True)
    subprocess.run(["openssl","pkey","-in",key,"-pubout","-outform","DER","-out",pub],check=True)
    data=json.dumps(dict(Product="WitherCC",Channel="stable",Platform="linux-x64",Package="portable-zip",
        Version=version,Url=f"https://witherlauncher.top/updates/linux-x64/Wither-{version}-linux-x64-update.zip",Size=src.stat().st_size,
        Sha256=hashlib.sha256(src.read_bytes()).hexdigest()),separators=(",",":")).encode()
    sig=subprocess.run(["openssl","dgst","-sha256","-sign",key],input=data,stdout=subprocess.PIPE,check=True).stdout
    envelope=h/"signed.json";envelope.write_text(json.dumps({"Payload":base64.b64encode(data).decode(),
        "Signature":base64.b64encode(sig).decode()}))
    env={k:v for k,v in os.environ.items() if not k.startswith(("QT","QML","LD_","XDG_"))}
    env.update(HOME=str(h),TMPDIR=str(tmp),WITHER_FIXTURE_PUBLIC=str(pub),QT_QPA_PLATFORM="offscreen",
        QT_QUICK_BACKEND="software",XDG_RUNTIME_DIR=str(run),XDG_DATA_HOME=str(h/"data"),XDG_CONFIG_HOME=str(h/"settings"))
    launched=None
    def matching():
        for p in Path("/proc").iterdir():
            if not p.name.isdigit():continue
            try:
                if Path(os.readlink(p/"exe"))==exe: yield int(p.name)
            except OSError: continue
    try:
        log=h/"startup.log"
        with log.open("wb") as stream:
            subprocess.run([exe,"--upgrade",envelope,src,profile],env=env,stdout=stream,
                stderr=subprocess.STDOUT,check=True,timeout=60,preexec_fn=isolate)
            until=time.monotonic()+35
            while time.monotonic()<until:
                ready=[p for p in h.glob(".wither-update-*/ready") if p.read_bytes()==(version+"\n").encode()]
                if ready and not (ready[0].parent/"worker.lock").exists():break
                time.sleep(.15)
            else: raise RuntimeError("real candidate did not signal startup: "+log.read_text(errors="replace")[-2000:])
            procs=list(matching())
            assert len(procs)==1,procs
            launched=os.pidfd_open(procs[0])
            assert marker.read_bytes()==f"WitherCC.LinuxPortable.v1\n{version}\n".encode()
            assert profileSentinel.read_bytes()==b"untouched"
            print(f"Actual full Linux Wither {version} bundle installed and GUI reached readiness; profile sentinel intact; IP sockets denied.")
    finally:
        if launched is not None:
            try: signal.pidfd_send_signal(launched,signal.SIGTERM)
            except ProcessLookupError: pass
            os.close(launched)
        else:
            for pid in matching():
                try:
                    fd=os.pidfd_open(pid); signal.pidfd_send_signal(fd,signal.SIGTERM);os.close(fd)
                except ProcessLookupError: pass

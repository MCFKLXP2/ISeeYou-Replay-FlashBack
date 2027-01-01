"""Cross-build self-contained Linux converters with Zig 0.14.1, Python 3.10+."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import hashlib, os, subprocess, sys, struct
root=Path(__file__).resolve().parents[1]
os.chdir(root)
default=root/"build/zig-0.14.1/ziglang/zig.exe"
zig=os.getenv("ZIG",str(default) if default.exists() else "zig")
build=root/"build/linux"
dist=root/"dist/v2.3.0/linux"
dist.mkdir(exist_ok=True,parents=True)
build.mkdir(exist_ok=True,parents=True)
(build/"tmp").mkdir(exist_ok=True)
for env in ("TMPDIR","TMP","TEMP"): os.environ[env]=str(build/"tmp")
os.environ.setdefault("ZIG_GLOBAL_CACHE_DIR", str(build/"zig-global"))
os.environ.setdefault("ZIG_LOCAL_CACHE_DIR", str(build/"zig-local"))
if subprocess.check_output([zig,"version"]).strip()!=b"0.14.1": raise SystemExit("expected Zig 0.14.1")
viewer=Path("src/inventory.html").read_bytes()
(build/"viewer.h").write_text("static constexpr unsigned char viewerBytes[]={\n"+
    "\n".join(",".join(map(str,viewer[i:i+40]))+"," for i in range(0,len(viewer),40))+"\n};\n",encoding="ascii")
z=Path("vendor/zlib")
mz=z/"contrib/minizip"
cfiles=sorted(z.glob("*.c"))+sorted(mz.glob("*.c"))
cppfiles=[Path("src")/(k+".cpp") for k in ("items","world","convert","archive")]+[Path("linux/main.cpp")]
def check_elf(path,machine):
    buf=path.read_bytes()
    assert buf[:6]==b"\x7fELF\x02\x01" and int.from_bytes(buf[18:20],"little")==machine
    start=struct.unpack_from("<Q",buf,32)[0]
    step,count=struct.unpack_from("<HH",buf,54)
    headers=[struct.unpack_from("<I",buf,start+i*step)[0] for i in range(count)]
    assert 1 in headers and not {2,3}.intersection(headers), "dynamic ELF"
    print(path.name,len(buf),hashlib.sha256(buf).hexdigest(),flush=True)
def compile_target(arch,base):
    folder=build/arch
    folder.mkdir(exist_ok=True)
    opts=["-target",arch+"-linux-musl","-mcpu=baseline","-O2","-DNDEBUG","-D_FILE_OFFSET_BITS=64","-D_LARGEFILE64_SOURCE=1",
          "-DHAVE_UNISTD_H","-Ivendor/zlib","-Ivendor/zlib/contrib/minizip","-Isrc","-Ivendor/json","-Ibuild/linux"]
    def compile_file(path):
        cpp=path.suffix==".cpp"
        obj=folder/(path.stem+".o")
        lang=["c++","-std=c++20","-fexceptions","-ffp-contract=off"] if cpp else ["cc","-std=gnu11","-Wno-deprecated-non-prototype"]
        subprocess.run([zig,*lang,*opts,"-c",path,"-o",obj],check=True)
        return obj
    print(str(base+1)+"% Compiling",arch,flush=True)
    with ThreadPoolExecutor(4) as pool:
        objects=[]
        for i,obj in enumerate(pool.map(compile_file,cfiles+cppfiles)):
            objects.append(obj)
            print(str(base+2+i*2)+"% "+arch+" "+obj.name,flush=True)
    dest=dist/("ReplayBridge-linux-"+arch)
    print(str(base+36)+"% Linking static musl and libc++ "+arch,flush=True)
    subprocess.run([zig,"c++",*opts,"-static","-s",*objects,"-o",dest],check=True)
    check_elf(dest,{"x86_64":62,"aarch64":183}[arch])
if __name__=="__main__":
    for i,arch in enumerate(sys.argv[1:] or ["x86_64","aarch64"]):
        compile_target(arch,50*i)
    print("100% Linux CLI ready",flush=True)

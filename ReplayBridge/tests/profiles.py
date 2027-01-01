"""Small wire fixtures exercise MCPR->Flashback framing, not a game playback claim."""
import json,struct,subprocess,zlib,uuid
from pathlib import Path
from zipfile import ZipFile
base=Path(__file__).resolve().parents[1]
area=base/"build"/("profiles-"+uuid.uuid4().hex[:8]);area.mkdir()
exe=base/"dist/v2.3.0/ReplayBridge.exe"
def vi(n): return bytes([n]) if n<128 else bytes([128|n%128])+vi(n>>7)
def st(s): return vi(len(s))+s.encode()
def frame(i,b=b"",t=0):
    payload=vi(i)+b
    return struct.pack(">II",t,len(payload))+payload
def registry(name,keys):
    return frame(7,st("minecraft:"+name)+vi(len(keys))+b"".join(st("minecraft:"+key)+bytes(1) for key in keys))
for i,(p,dv) in enumerate(zip([767,767,768,768,769,770,771,772,772,773,773,774],[3953,3955,4080,4082,4189,4325,4435,4438,4440,4554,4556,4671])):
    v="1.21"+("."+str(i) if i else "");src=area/(v+".mcpr")
    login,pos,col=(43,64,39) if p==767 else (44,66,40) if p<770 else (43,65,39) if p<773 else (48,70,44)
    doc=dict(mcversion=v,protocol=p,fileFormat="MCPR",fileFormatVersion=14,duration=2500)
    raw=frame(2,bytes(16)+st("QAUser")+bytes(1))+frame(14,vi(1)+st("minecraft")+st("core")+st(v))
    raw+=registry("worldgen/biome",["b"+str(x) for x in range(64 if p==767 else 65)])
    raw+=registry("dimension_type",["overworld","overworld_caves","the_nether","the_end"])+frame(3)
    world=st("minecraft:overworld")
    raw+=frame(login,struct.pack(">IBB",17,0,1)+world+bytes([32,5,5,0,1,0,0])+world+bytes(8)+bytes([3,255,0,0,0,0])+ (bytes([63]) if p>=768 else b"")+bytes(1))
    raw+=frame(pos,bytes(34 if p==767 else 61))
    sections=bytes(24*(8 if p<770 else 6))
    column=bytes(8)+(bytes([10,0]) if p<770 else bytes(1))+vi(len(sections))+sections+bytes(7)
    raw+=frame(col,column,100)+frame(col,column,1500)
    with ZipFile(src,"x") as z:
        z.writestr("metaData.json",json.dumps(doc));z.writestr("recording.tmcpr",raw)
        z.writestr("recording.tmcpr.crc32",str(zlib.crc32(raw)))
    out=src.with_suffix(".zip")
    subprocess.run([exe,"--convert",src,out],timeout=10,check=True)
    with ZipFile(out) as z:
        meta=json.loads(z.read("metadata.json"));assert z.testzip() is None
        assert (meta["version_string"],meta["protocol_version"],meta["data_version"],meta["total_ticks"])==(v,p,dv,50)
        assert z.read("iseeyou/packets.bin")==raw and z.read("level_chunk_caches/0")[4:]==vi(col)+column
        assert z.read("c0.flashback")[:4]==bytes.fromhex("d780e884")
        print("PASS",v,p,dv)
print("PASS 12 profiles",area)

"""Run on Linux against a completed MCPR; no server, internet or GUI needed."""
import argparse, hashlib, json, subprocess, tempfile, uuid
from pathlib import Path
from zipfile import ZipFile
p=argparse.ArgumentParser()
p.add_argument("converter",type=Path)
p.add_argument("mcpr",type=Path)
p.add_argument("--windows-zip",type=Path,help="optional: ZIP made by ReplayBridge 1.1 on Windows")
args=p.parse_args()
def sha(f):
    with f.open("rb") as src:
        digest=hashlib.sha256()
        for b in iter(lambda:src.read(65536),b""):digest.update(b)
        return digest.digest()
def equal(a,key,b,other):
    with a.open(key) as left,b.open(other) as right:
        for part in iter(lambda:left.read(65536),b""):
            if part!=right.read(len(part)):raise ValueError("mismatch: "+key)
        if right.read(1):raise ValueError("length: "+key)
def check(ok,message):
    if not ok:raise ValueError(message)
def convert(src,dst,code):
    r=subprocess.run([args.converter.resolve(),"--convert",src,dst],timeout=1800)
    check(r.returncode==code,"unexpected converter exit: "+str(r.returncode))
before=sha(args.mcpr)
with tempfile.TemporaryDirectory(prefix="ReplayBridge-") as t:
    dst=Path(t)/"复核 测试.zip"
    convert(args.mcpr,dst,0)
    with ZipFile(dst) as output,ZipFile(args.mcpr) as original:
        check(output.testzip() is None,"ZIP CRC")
        meta=json.loads(output.read("metadata.json"))
        check(uuid.UUID(meta["uuid"]).version==4 and meta["name"]==dst.stem,"metadata")
        with output.open("c0.flashback") as actions:check(actions.read(4)==bytes.fromhex("d780e884"),"action magic")
        for key,other in [("metaData.json","iseeyou/metaData.json"),("markers.json","iseeyou/markers.json"),("inventory.jsonl","inventory.jsonl"),("inventory-format.json","iseeyou/inventory-format.json")]:
            if key in original.namelist():equal(original,key,output,other)
        if "inventory-format.json" in original.namelist():equal(original,"recording.tmcpr",output,"iseeyou/packets.bin")
        if args.windows_zip:
            with ZipFile(args.windows_zip) as other:
                check(set(other.namelist())==set(output.namelist()),"entry names")
                mirror=json.loads(other.read("metadata.json"))
                for d in (meta,mirror):d.pop("uuid");d.pop("name")
                check(meta==mirror,"metadata mismatch")
                for k in output.namelist():
                    if k!="metadata.json":equal(other,k,output,k)
    previous=sha(dst);convert(args.mcpr,dst,1);check(sha(dst)==previous,"overwrite")
    bad=Path(t)/"invalid.mcpr";bad.write_bytes(b"not an archive")
    convert(bad,bad.with_suffix(".zip"),1)
    check(not bad.with_suffix(".zip").exists() and not list(Path(t).glob(".rb-*")),"leftover staging")
check(sha(args.mcpr)==before,"input changed")
print("PASS: conversion, tracks, no overwrite, bad input, cleanup")

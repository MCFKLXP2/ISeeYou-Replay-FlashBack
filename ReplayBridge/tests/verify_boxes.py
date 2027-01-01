"""Offline regression: preserve recorded item slots in MCPR, Flashback and nested contents."""
import argparse,json,zipfile,zlib,hashlib
from pathlib import Path
parser=argparse.ArgumentParser()
parser.add_argument("archive", type=Path)
parser.add_argument("--source", type=Path)
args=parser.parse_args()
def check(path):
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None
        fb="iseeyou/packets.bin" in z.namelist()
        raw=z.read("iseeyou/packets.bin" if fb else "recording.tmcpr")
        data=z.read("inventory.jsonl")
        seal=z.read(("iseeyou/" if fb else "")+"inventory-format.json")
        fmt=json.loads(seal)
        assert fmt["schema"]==1 and fmt["layers"]==4 and fmt["nestedLayers"]==3
        assert zlib.crc32(raw)==fmt["crc"]
        if fb:
            summary=json.loads(z.read("iseeyou/summary.json"))
            assert summary["nestedLayers"]==3 and summary["layers"]==4
        assert not any(x in data for x in (b"custom_data",b"nether_star",b"ICU_SECRET"))
        assert b"ICU_SECRET" not in raw
        event=next(e for e in map(json.loads,data.splitlines()) if e.get("slot")==9 and e.get("item"))
        item=event["item"]
        def inside(stack):
            entries=stack["components"]["minecraft:container"]
            slots={v["slot"]:v["item"] for v in entries}
            assert len(slots)==len(entries)
            return slots
        for key in ("shulker_box","red_shulker_box"):
            assert item["id"]=="minecraft:"+key and set(inside(item))=={7}
            item=inside(item)[7]
        assert item["id"]=="minecraft:blue_shulker_box"
        items=inside(item)
        assert set(items)=={7,26} and items[26]["id"]=="minecraft:emerald" and items[26]["count"]==13
        assert items[7]["id"]=="minecraft:lime_shulker_box" and not inside(items[7])
        assert "minecraft:emerald" in event["snbt"]
        print("PASS",path.name,"slot=27 emerald=13 no depth 4/custom_data",hashlib.sha256(data).hexdigest())
        return data,raw,seal
result=check(args.archive)
if args.source: assert result==check(args.source)

"""Rebuild the redistributable demo source pack from an extracted LibreQuake v0.09-beta lite release."""
import hashlib
import json
import shutil
import struct
import sys
from pathlib import Path

RELEASE = "https://github.com/lavenderdotpet/LibreQuake/releases/tag/v0.09-beta"
PAKS = ("0dd895a425e75d9908025dcfe340f75f5b8166ada68b2d7ee54d8d91d29378ff",
        "28423c01836341d9e3c6465b407a44ae94e4e29e954544a67739686850e39365")
MODELS = """v_shot v_nail v_rock v_rock2 spike grenade missile player soldier dog enforcer ogre shambler
armor g_shot g_nail g_nail2 g_rock g_rock2 invulner suit quaddama m_s_key m_g_key w_s_key w_g_key bolt2"""
BOXES = "b_bh10 b_bh25 b_bh100 b_shell0 b_shell1 b_nail0 b_nail1 b_rock0 b_rock1 b_explob"
SOUNDS = """weapons/guncock weapons/rocket1i weapons/grenade weapons/sgun1 weapons/r_exp3 dog/dattack1
soldier/sattck1 ogre/ogsawatk shambler/sattck1 knight/sword1 wizard/wattack demon/dhit2 zombie/z_shot1
boss1/throw enforcer/enfire ambience/comp1"""


def palette():
    # Original LTech27 colour ramps for the 16x16 indexed material format.
    endpoints = [
        ("05090d", "f0f3ed"), ("171211", "af8360"), ("101823", "bdcbd3"), ("08100c", "a9b393"),
        ("180c10", "ca5254"), ("171911", "baa34e"), ("221510", "d59862"), ("1a1412", "b9946d"),
        ("c6a9b0", "301e30"), ("dfa1b5", "3a202e"), ("e6d6c3", "443b53"), ("9eaea3", "263b34"),
        ("f2d876", "85502c"), ("5686a3", "182941"), ("4a171c", "fb824c"), ("f6ddab", "70334e"),
    ]
    values = bytearray()
    for lo, hi in endpoints:
        for i in range(16):
            t = (i / 15) ** 1.08
            values.extend(round(a + (b-a)*t) for a,b in zip(bytes.fromhex(lo), bytes.fromhex(hi)))
    return bytes(values)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def extract(upstream, out):
    files = {}
    for i, expected in enumerate(PAKS):
        blob = (upstream / f"pak{i}.pak").read_bytes()
        if digest(blob) != expected:
            raise ValueError(f"Unexpected LibreQuake lite pak{i}")
        pos, size = struct.unpack_from("<ii", blob, 4)
        for entry, offset, length in struct.iter_unpack("<56sii", blob[pos:pos+size]):
            files[entry.split(b"\0", 1)[0].decode()] = (i, blob[offset:offset+length])
    names = (["maps/lq_e0m1.bsp", "gfx.wad", "progs/s_light.spr", "progs/s_explod.spr"] +
             [f"progs/{name}.mdl" for name in MODELS.split()] +
             [f"maps/{name}.bsp" for name in BOXES.split()] +
             [f"sound/{name}.wav" for name in SOUNDS.split()])
    out.mkdir(parents=True, exist_ok=True)
    entries = []
    records = {}
    payload = bytearray(b"PACK" + bytes(8))
    for original in sorted(names + ["gfx/palette.lmp"]):
        name = "maps/e1m1.bsp" if original == "maps/lq_e0m1.bsp" else original
        if original == "gfx/palette.lmp":
            data, source = palette(), "LTech27 indexed colour ramps"
        else:
            pak, data = files[original]
            source = f"pak{pak}.pak/{original}"
        records[name] = {"source": source, "sha256": digest(data)}
        entries.append(struct.pack("<56sii", name.encode(), len(payload), len(data)))
        payload.extend(data)
    struct.pack_into("<ii", payload, 4, len(payload), len(entries)*64)
    payload.extend(b"".join(entries))
    (out / "demo.pak").write_bytes(payload)
    music = (upstream / "music/track06.ogg").read_bytes()
    (out / "track06.ogg").write_bytes(music)
    metadata = {"release": RELEASE, "sourceMap": "lq_e0m1", "packSha256": digest(payload),
                "music": {"source": "music/track06.ogg", "sha256": digest(music)}, "entries": records}
    (out / "sources.json").write_text(json.dumps(metadata, indent=2)+"\n", encoding="utf-8")
    notices = out / "licenses"
    notices.mkdir(exist_ok=True)
    for name in ["COPYING", "CREDITS", "README-IMPORTANT-LICENCE-INFO", "freedoom-docs/COPYING.adoc", "freedoom-docs/CREDITS"]:
        dest = notices / name
        dest.parent.mkdir(exist_ok=True)
        shutil.copyfile(upstream / "docs" / name, dest)


if __name__ == "__main__":
    extract(Path(sys.argv[1]), Path(sys.argv[2]))

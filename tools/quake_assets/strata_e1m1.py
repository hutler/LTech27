"""Bake Strata materials from the original indexed images in the Quake GLB cook."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import struct
from tempfile import TemporaryDirectory

from PIL import Image
import numpy as np
from strata_material import generate


# Assets used by the E1M1 client, including first-person guns and the co-op player.
MODELS = """v_shot v_nail v_rock v_rock2 player soldier dog armor g_shot g_nail g_nail2
g_rock g_rock2 invulner suit quaddama spike grenade missile""".split()
BOXES = "b_bh10 b_bh25 b_bh100 b_shell0 b_shell1 b_nail0 b_nail1 b_rock0 b_rock1 b_explob".split()
MAPS = ("base", "normal", "height", "rough", "ao", "metal")

# Normal strength, base smoothness, smoothness variation, exposed metal, parallax UV offset.
PROFILES = {
    "terrain": (2.0, .13, .22, 0, .013),
    "paint": (1.6, .31, .29, .20, .007),
    "machinery": (1.8, .40, .32, .62, .009),
    "crate": (1.45, .21, .24, 0, .006),
    "panel": (.85, .42, .20, .10, 0),
    "weapon": (1.25, .38, .28, .52, 0),
    "skin": (.85, .20, .24, 0, 0),
}


def profile_for(asset, name):
    if asset == "e1m1":
        if name.startswith(("*", "sky")) or name == "trigger":
            return None
        if name.startswith(("ground", "uwall", "may_drt", "may_rck", "med_bigdirt", "rw33", "w94")):
            return "terrain"
        if name.startswith("crate"):
            return "crate"
        if name.startswith(("tlight", "sliplite", "+", "switch", "basebutn", "z_exit", "tek_lit")):
            return "panel"
        if name.startswith(("comp", "plat", "sfloor", "twall", "slip", "key", "met", "tek_flr", "t_met",
                            "treadplate", "t_trim", "t_tech", "aq", "doortrak")):
            return "machinery"
        return "paint"
    if asset in ("dog", "player", "soldier", "suit", "enforcer", "ogre", "shambler"):
        return "skin"
    if asset in BOXES:
        return "paint"
    return "weapon"


def source_images(glb):
    data = glb.read_bytes()
    size, = struct.unpack_from("<I", data, 12)
    if data[:4] != b"glTF" or data[16:20] != b"JSON" or data[24+size:28+size] != b"BIN\0":
        raise ValueError(f"Expected embedded glTF 2.0 images in {glb}")
    model = json.loads(data[20:20+size])
    for mat in model["materials"]:
        tex = mat["pbrMetallicRoughness"].get("baseColorTexture")
        if tex is None:
            continue
        image = model["images"][model["textures"][tex["index"]]["source"]]
        view = model["bufferViews"][image["bufferView"]]
        offset = 28 + size + view.get("byteOffset", 0)
        yield mat["name"], data[offset:offset+view["byteLength"]]


def write_dds(path, image, kind):
    # Wicked streams individual DX10 DDS subresources by file offset. Power-of-two dimensions
    # reconstruct exactly when the streamer doubles a resident mip, including legacy MDL skins.
    width, height = (1 << (n - 1).bit_length() for n in image.size)
    if image.size != (width, height):
        image = image.resize((width, height), Image.Resampling.NEAREST)
    fmt, channels = {"base": (28, 4), "orm": (28, 4), "normal": (49, 2), "height": (61, 1)}[kind]
    mode = "L" if kind == "height" else "RGB" if kind == "normal" else "RGBA"
    pixels = np.asarray(image.convert(mode), dtype=np.float32).reshape(height, width, -1) / 255
    if kind == "base":
        rgb = pixels[:, :, :3]
        rgb[:] = np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055) ** 2.4)
    elif kind == "normal":
        pixels = pixels * 2 - 1
    levels = max(width, height).bit_length()
    header = [124, 0x2100F, height, width, width * channels, 0, levels, *([0] * 11),
              32, 4, int.from_bytes(b"DX10", "little"), 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0]
    with path.open("wb") as stream:
        stream.write(b"DDS " + struct.pack("<31I5I", *header, fmt, 3, 0, 1, 0))
        for level in range(levels):
            packed = pixels.copy()
            if kind == "base":
                rgb = packed[:, :, :3]
                rgb[:] = np.where(rgb <= .0031308, rgb * 12.92, 1.055 * rgb ** (1 / 2.4) - .055)
            elif kind == "normal":
                packed /= np.maximum(np.linalg.norm(packed, axis=2, keepdims=True), 1e-6)
                packed = packed * .5 + .5
            stream.write(np.rint(packed[:, :, :channels].clip(0, 1) * 255).astype("uint8").tobytes())
            if level + 1 < levels:
                h, w, c = pixels.shape
                pixels = pixels.reshape(max(1, h//2), min(2, h), max(1, w//2), min(2, w), c).mean(axis=(1, 3))


def bake_surfaces(glb, out):
    out.mkdir(parents=True, exist_ok=True)
    for name, pixels in source_images(glb):
        if not name.startswith(("sky", "*")):
            continue
        with Image.open(io.BytesIO(pixels)) as image:
            if name.startswith("*"):
                write_dds(out / (name[1:] + ".dds"), image, "base")
                continue
            width, height = image.size
            if image.mode != "P" or width != 2 * height:
                raise ValueError(f"Expected two indexed square sky layers in {name}")
            front = image.crop((0, 0, height, height))
            clouds = np.array(front.convert("RGBA"))
            # Premultiply transparent texels before filtering so distant mips retain cloud coverage.
            clouds[np.asarray(front) == 0] = 0
            write_dds(out / (name + "-cloud.dds"), Image.fromarray(clouds), "base")
            write_dds(out / (name + "-back.dds"), image.crop((height, 0, width, height)), "base")


def bake(pixels, profile, directory):
    with Image.open(io.BytesIO(pixels)) as image:
        source = image.convert("RGBA")
    strength, smooth, variation, metal, _ = PROFILES[profile]
    settings = {
        "normal": {"strength": strength, "detail": .22, "dx": False},
        "height": {"contrast": 1.12},
        "smooth": {"level": smooth, "variation": variation},
        "metal": {"amount": metal, "threshold": .30, "softness": .32},
        "ao": {"strength": .90, "radius": 4},
    }
    # Original artwork already tiles (and model skins contain UV islands).
    # Strata's wrapped filters preserve registration without edge blending or upscaling.
    result = generate(source.convert("RGB"), maps=MAPS, settings=settings, preset="generic")
    if result.size != source.size or result.normal_y != "gl":
        raise ValueError("Unexpected Strata map size or normal orientation")
    maps = result.maps
    if source.getextrema()[3][0] < 255:
        maps["base"].putalpha(source.getchannel("A"))
    for name in MAPS:
        maps[name].save(directory / (name + ".png"))
    # Wicked samples R/G/B as occlusion, roughness, metallic and multiplies A by reflectance.
    maps["orm"] = Image.merge("RGB", (maps["ao"], maps["rough"], maps["metal"]))
    maps["orm"].save(directory / "orm.png")
    for kind in ("base", "normal", "orm", "height"):
        write_dds(directory / (kind + ".dds"), maps[kind], kind)


def main(source, out, all_models=False):
    group = {"e1m1": source / "maps/e1m1.bsp.glb"}
    group.update({n: source / "progs" / (n + ".mdl.glb") for n in MODELS})
    group.update({n: source / "maps" / (n + ".bsp.glb") for n in BOXES})
    if all_models:
        for model in sorted((source / "progs").glob("*.mdl.glb")):
            group[model.name.removesuffix(".mdl.glb")] = model
    out.mkdir(parents=True, exist_ok=True)
    catalog = {"generator": "Strata", "version": 2, "normalY": "gl", "assets": {}, "excluded": []}
    with TemporaryDirectory(dir=out) as tmp:
        staging = Path(tmp)
        for asset, path in group.items():
            materials = catalog["assets"][asset] = {}
            for name, pixels in source_images(path):
                profile = profile_for(asset, name)
                if profile is None:
                    catalog["excluded"].append(name)
                    continue
                work = staging / "set"
                work.mkdir()
                bake(pixels, profile, work)
                # Immutable directories keep the previous catalog usable until the new one is complete.
                digest = hashlib.sha256()
                for file in sorted(work.iterdir()):
                    digest.update(file.read_bytes())
                folder = "sets/" + digest.hexdigest()
                dest = out / folder
                dest.parent.mkdir(exist_ok=True)
                if dest.exists():
                    shutil.rmtree(work)
                else:
                    work.rename(dest)
                materials[name] = {"set": folder, "profile": profile, "parallax": PROFILES[profile][-1]}
        manifest = staging / "manifest.json"
        manifest.write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
        os.replace(manifest, out / manifest.name)
    print(f"Strata: {sum(map(len, catalog['assets'].values()))} material bindings in {len(group)} assets")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("converted", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--surfaces", type=Path, help="Also cook layered sky and turbulent surface textures")
    parser.add_argument("--all-models", action="store_true", help="Bake every model selected for the demo")
    args = parser.parse_args()
    if args.surfaces:
        bake_surfaces(args.converted / "maps/e1m1.bsp.glb", args.surfaces)
    main(args.converted, args.output, args.all_models)

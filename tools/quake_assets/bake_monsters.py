"""Rebuild the redistributable enemy GLBs. Run with Python 3.11 and bpy 4.5.

uv run --python 3.11 --with bpy==4.5.3 python tools/quake_assets/bake_monsters.py
"""

import io
import json
import struct
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.request import urlopen

import bpy
from mathutils import Matrix

REV = "b8a85baa94629a5acf5f1b81aa61a1eb3f39812f"
BASE = f"https://raw.githubusercontent.com/lavenderdotpet/LibreQuake/{REV}/"
OUT = Path(__file__).resolve().parents[2] / "game/quake/monsters"
# Authored poses use the Quake 10 Hz frame layout, including the Ogre's 24 fps authoring scene.
CLIPS = {
    "soldier": {
        "idle": (1, 8),
        "move": (74, 81),
        "attack": (82, 90),
        "hurt": (41, 46),
        "death": (9, 18),
    },
    "dog": {
        "idle": (70, 78),
        "move": (49, 60),
        "attack": (1, 8),
        "hurt": (27, 32),
        "death": (9, 17),
    },
    "ogre": {
        "idle": (1, 9),
        "move": (26, 33),
        "attack": (62, 67),
        "hurt": (68, 72),
        "death": (113, 126),
    },
    "shambler": {
        "idle": (1, 17),
        "move": (30, 35),
        "attack": (66, 77),
        "hurt": (78, 83),
        "death": (84, 94),
    },
}


def fetch(path):
    with urlopen(BASE + path, timeout=60) as response:
        return response.read()


class Glb:
    def __init__(self):
        self.data = io.BytesIO()
        self.doc = {
            "asset": {"version": "2.0", "generator": "LTech27 LibreQuake rig cook"},
            "bufferViews": [],
            "accessors": [],
            "nodes": [],
            "animations": [],
        }

    def view(self, data):
        self.data.write(bytes(-self.data.tell() % 4))
        views = self.doc["bufferViews"]
        views.append(
            {"buffer": 0, "byteOffset": self.data.tell(), "byteLength": len(data)}
        )
        self.data.write(data)
        return len(views) - 1

    def accessor(self, rows, kind, component=5126, bounds=False):
        columns = list(zip(*rows))
        fmt = {5126: "f", 5123: "H"}[component]
        pack = struct.Struct("<" + fmt * len(columns)).pack
        view = self.view(b"".join(pack(*row) for row in rows))
        item = {
            "bufferView": view,
            "componentType": component,
            "count": len(rows),
            "type": kind,
        }
        if bounds:
            item.update(min=list(map(min, columns)), max=list(map(max, columns)))
        self.doc["accessors"].append(item)
        return len(self.doc["accessors"]) - 1

    def save(self, path):
        buffer = self.data.getvalue()
        self.doc["buffers"] = [{"byteLength": len(buffer)}]
        header = json.dumps(self.doc, separators=(",", ":"), allow_nan=False).encode()
        header += b" " * (-len(header) % 4)
        buffer += bytes(-len(buffer) % 4)
        path.write_bytes(
            struct.pack("<4sII", b"glTF", 2, 28 + len(header) + len(buffer))
            + struct.pack("<I4s", len(header), b"JSON")
            + header
            + struct.pack("<I4s", len(buffer), b"BIN\0")
            + buffer
        )


def bake(name, source):
    bpy.ops.wm.open_mainfile(filepath=str(source), load_ui=False, use_scripts=False)
    scene = bpy.context.scene
    (mesh_obj,) = (o for o in scene.objects if o.type == "MESH" and o.find_armature())
    arm = mesh_obj.find_armature()
    mesh = mesh_obj.data
    # Export in metres, with identity mesh and armature transforms. Put the feet at ground level.
    scene.frame_set(CLIPS[name]["idle"][0])
    deps = bpy.context.evaluated_depsgraph_get()
    posed = mesh_obj.evaluated_get(deps)
    floor = min((posed.matrix_world @ v.co).z for v in posed.data.vertices)
    axes = Matrix(((0, -1, 0, 0), (0, 0, 1, -floor), (-1, 0, 0, 0), (0, 0, 0, 1)))
    basis = Matrix.Scale(1 / 32, 4) @ axes

    # Skin transforms retain rotations and translations; unit conversion does not scale bones.
    def joint_matrix(m):
        return (
            basis
            @ arm.matrix_world
            @ m
            @ Matrix.Scale(32 / arm.matrix_world.to_scale().x, 4)
        )

    weights = []
    for v in mesh.vertices:
        pairs = [
            (mesh_obj.vertex_groups[g.group].name, g.weight)
            for g in v.groups
            if g.weight > 0
        ]
        pairs = sorted(
            (p for p in pairs if arm.data.bones.get(p[0])), key=lambda p: -p[1]
        )[:4]
        if not pairs:
            raise ValueError(f"{name}: unweighted vertex {v.index}")
        weights.append(pairs)
    used = {b for pairs in weights for b, _ in pairs}
    if name == "soldier":
        used.update(
            (
                "Bone",
                "Bone.001",
                "Bone.002",
                "Bone.003",
                "Bone.006",
                "Arm.L.006",
                "Arm.R.006",
                "Leg.L.004",
                "Leg.R.004",
            )
        )
    bones = [b for b in arm.data.bones if b.name in used]
    index = {b.name: i for i, b in enumerate(bones)}
    # Several IK targets carry skin weights. Bake their world motion relative to a
    # physical limb so vertices follow the corpse after animation stops.
    soldier_parents = {
        "Bone": "Bone.001",
        "ForearmIK.L": "Arm.L.006",
        "ForearmIK.R": "Arm.R.006",
        "ShinIK.L": "Leg.L.004",
        "ShinIK.R": "Leg.R.004",
    }
    parents = []
    for b in bones:
        p = b.parent
        while p and p.name not in index:
            p = p.parent
        parent = soldier_parents.get(b.name) if name == "soldier" else None
        parents.append(index[parent] if parent else index[p.name] if p else -1)
    rest = [joint_matrix(b.matrix_local) for b in bones]
    g = Glb()
    doc = g.doc
    for i, b in enumerate(bones):
        m = rest[i] if parents[i] < 0 else rest[parents[i]].inverted() @ rest[i]
        t, q, scale = m.decompose()
        node = {
            "name": b.name,
            "translation": list(t),
            "rotation": [q.x, q.y, q.z, q.w],
            "scale": list(scale),
        }
        children = [j for j, p in enumerate(parents) if p == i]
        if children:
            node["children"] = children
        doc["nodes"].append(node)
    root = len(bones)
    doc["nodes"].append({"name": name, "mesh": 0, "skin": 0})
    doc["scenes"] = [{"nodes": [root] + [i for i, p in enumerate(parents) if p < 0]}]
    doc["scene"] = 0
    inv = [[v for row in m.inverted().transposed() for v in row] for m in rest]
    doc["skins"] = [
        {
            "name": "skeleton",
            "joints": list(range(root)),
            "inverseBindMatrices": g.accessor(inv, "MAT4"),
        }
    ]
    mesh.calc_loop_triangles()
    attrs = {
        key: [] for key in ("POSITION", "NORMAL", "TEXCOORD_0", "JOINTS_0", "WEIGHTS_0")
    }
    transform = basis @ mesh_obj.matrix_world
    normal_matrix = transform.to_3x3().inverted().transposed()
    lookup, indices = {}, []
    for tri in mesh.loop_triangles:
        for loop_index in tri.loops:
            vi = mesh.loops[loop_index].vertex_index
            uv = mesh.uv_layers.active.data[loop_index].uv
            normal = mesh.corner_normals[loop_index].vector
            key = (vi, tuple(uv), tuple(normal))
            if key not in lookup:
                lookup[key] = len(lookup)
                pairs = weights[vi]
                total = sum(w for _, w in pairs)
                attrs["POSITION"].append(tuple(transform @ mesh.vertices[vi].co))
                attrs["NORMAL"].append(tuple((normal_matrix @ normal).normalized()))
                attrs["TEXCOORD_0"].append((uv.x, 1 - uv.y))
                attrs["JOINTS_0"].append(
                    [index[b] for b, _ in pairs] + [0] * (4 - len(pairs))
                )
                attrs["WEIGHTS_0"].append(
                    [w / total for _, w in pairs] + [0] * (4 - len(pairs))
                )
            indices.append((lookup[key],))
    attributes = {
        k: g.accessor(
            rows,
            "VEC" + str(len(rows[0])),
            5123 if k == "JOINTS_0" else 5126,
            k == "POSITION",
        )
        for k, rows in attrs.items()
    }
    doc["meshes"] = [
        {
            "name": name,
            "primitives": [
                {
                    "attributes": attributes,
                    "indices": g.accessor(indices, "SCALAR", 5123),
                    "material": 0,
                }
            ],
        }
    ]
    doc["images"] = [
        {
            "name": name + "-skin",
            "mimeType": "image/png",
            "bufferView": g.view(
                fetch("lq1/progs/src/textures/" + name + ".mdl.0.png")
            ),
        }
    ]
    doc["textures"] = [{"source": 0}]
    doc["materials"] = [
        {
            "name": name + "-skin",
            "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0},
                "metallicFactor": 0,
                "roughnessFactor": 0.9,
            },
        }
    ]
    for clip, (first, last) in CLIPS[name].items():
        frames = list(range(first, last + 1))
        frames.append(first if clip in ("idle", "move") else last)
        times = g.accessor(
            [(i * 0.1,) for i in range(len(frames))], "SCALAR", bounds=True
        )
        tracks = [[[], [], []] for b in bones]
        for f in frames:
            scene.frame_set(f)
            pose = [joint_matrix(arm.pose.bones[b.name].matrix) for b in bones]
            for i, (ts, qs, ss) in enumerate(tracks):
                local = (
                    pose[i]
                    if parents[i] < 0
                    else pose[parents[i]].inverted_safe() @ pose[i]
                )
                t, q, scale = local.decompose()
                quat = [q.x, q.y, q.z, q.w]
                if qs and sum(a * b for a, b in zip(qs[-1], quat)) < 0:
                    quat = [-v for v in quat]
                ts.append(tuple(t))
                qs.append(quat)
                ss.append(tuple(scale))
        samplers, channels = [], []
        for i, track in enumerate(tracks):
            for path, rows in zip(("translation", "rotation", "scale"), track):
                channels.append(
                    {"sampler": len(samplers), "target": {"node": i, "path": path}}
                )
                samplers.append(
                    {
                        "input": times,
                        "output": g.accessor(rows, "VEC" + str(len(rows[0]))),
                    }
                )
        doc["animations"].append(
            {"name": clip, "samplers": samplers, "channels": channels}
        )
    g.save(OUT / (name + ".glb"))
    print(name, len(bones), "joints;", len(indices) // 3, "triangles")


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory() as folder:
        for name in CLIPS:
            file = Path(folder) / (name + ".blend")
            file.write_bytes(fetch("lq1/progs/src/" + name + ".mdl.blend"))
            bake(name, file)
    for name in ("COPYING", "CREDITS"):
        (OUT / name).write_bytes(fetch("docs/" + name))

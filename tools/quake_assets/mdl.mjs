import { Reader, check, imageSize, indexedPng, nameAt } from './binary.mjs';
import { Glb, cross, diff, spatial, unit } from './glb.mjs';

export function intervals(reader, count) {
    let previous = 0;
    return Array.from({ length: count }, () => {
        const end = reader.float();
        check(end > previous, 'Group intervals must be increasing');
        const duration = end - previous;
        previous = end;
        return duration;
    });
}

function frame(reader, vertices, duration) {
    reader.take(8); // compressed bounds
    const name = nameAt(reader.take(16), 0, 16);
    return { name, duration, packed: reader.take(vertices * 4) };
}

function clips(poses, groups) {
    const result = [];
    for (const [i, group] of groups.entries()) {
        const stem = poses[group.first].name.replace(/\d+$/, '') || 'pose';
        const previous = result.at(-1);
        // A grouped frame animates by itself; individual frames with contiguous names form a clip.
        if (!group.grouped && previous && !previous.grouped && previous.stem === stem) previous.count++;
        else
            result.push({
                stem,
                name: stem,
                first: group.first,
                count: group.count,
                grouped: group.grouped,
                frame: i,
            });
    }
    const seen = new Map();
    for (const c of result) {
        const occurrence = (seen.get(c.stem) || 0) + 1;
        seen.set(c.stem, occurrence);
        if (occurrence > 1) c.name += `_${occurrence}`;
    }
    return result;
}

export function mdl(bytes, { palette, units = 32, build = false } = {}) {
    const r = new Reader(bytes);
    check(r.take(4).toString() === 'IDPO' && r.int() === 6, 'Expected MDL IDPO version 6');
    const scale = r.vec3(),
        origin = r.vec3();
    r.float();
    r.vec3(); // radius, eye offset
    const skins = r.count(1024),
        width = r.count(8192),
        height = r.count(8192),
        pixels = imageSize(width, height);
    const vertices = r.count(),
        triCount = r.count(262144),
        frameCount = r.count(2048);
    const sync = r.int(),
        flags = r.int();
    r.float();
    const skinGroups = [];
    for (let i = 0; i < skins; i++) {
        const type = r.int();
        check(type === 0 || type === 1, 'Unknown MDL skin type');
        const durations = type ? intervals(r, r.count(1024)) : [0];
        skinGroups.push(durations.map((duration) => ({ duration, pixels: r.take(pixels) })));
    }
    const uv = [];
    for (let i = 0; i < vertices; i++) uv.push({ seam: r.int() !== 0, s: r.int(), t: r.int() });
    const indices = [],
        lookup = new Map(),
        outputVertices = [],
        st = [];
    const sourceTriangles = [];
    for (let i = 0; i < triCount; i++) {
        const front = r.int() !== 0,
            triangle = [r.int(), r.int(), r.int()];
        check(
            triangle.every((v) => v >= 0 && v < vertices),
            'Invalid MDL triangle vertex',
        );
        // Quake alias face order is clockwise. Keep glTF front faces counterclockwise.
        triangle.reverse();
        sourceTriangles.push(triangle);
        for (const v of triangle) {
            const seam = !front && uv[v].seam,
                key = v * 2 + Number(seam);
            if (!lookup.has(key)) {
                lookup.set(key, outputVertices.length);
                outputVertices.push(v);
                st.push((uv[v].s + (seam ? width * 0.5 : 0) + 0.5) / width, (uv[v].t + 0.5) / height);
            }
            indices.push(lookup.get(key));
        }
    }
    const poses = [],
        groups = [];
    for (let i = 0; i < frameCount; i++) {
        const type = r.int();
        check(type === 0 || type === 1, 'Unknown MDL frame type');
        let durations = [0.1];
        if (type) {
            const n = r.count(2048);
            r.take(8);
            durations = intervals(r, n);
        }
        groups.push({ first: poses.length, count: durations.length, grouped: Boolean(type) });
        for (const duration of durations) poses.push(frame(r, vertices, duration));
    }
    const animations = clips(poses, groups);
    const summary = {
        format: 'MDL6',
        vertices,
        triangles: triCount,
        frames: frameCount,
        poses: poses.length,
        skins,
        skinImages: skinGroups.flat().length,
        clips: animations.map((c) => c.name),
    };
    if (!build) return { summary };
    check(
        outputVertices.length * poses.length <= 8_000_000 && poses.length <= 2048,
        'Model too large for morph animation',
    );
    const glb = new Glb('Quake alias model');
    const skinMaterials = skinGroups.map((group, i) =>
        group.map((f, j) => ({
            duration: f.duration,
            material: glb.material(`skin_${i}_${j}`, indexedPng(width, height, f.pixels, palette)),
        })),
    );
    function decodePose(pose) {
        const positions = [],
            acc = Array.from({ length: vertices }, () => [0, 0, 0]);
        for (let v = 0; v < vertices; v++)
            positions.push(
                spatial(
                    scale.map((factor, k) => origin[k] + factor * pose.packed[v * 4 + k]),
                    units,
                ),
            );
        for (const tri of sourceTriangles) {
            const [a, b, c] = tri.map((i) => positions[i]);
            const n = cross(diff(b, a), diff(c, a));
            for (const i of tri) for (let k = 0; k < 3; k++) acc[i][k] += n[k];
        }
        const normals = acc.map(unit);
        return {
            position: outputVertices.flatMap((v) => positions[v]),
            normal: outputVertices.flatMap((v) => normals[v]),
        };
    }
    const base = decodePose(poses[0]);
    const primitive = {
        material: skinMaterials[0][0].material,
        indices: glb.accessor(indices, 'SCALAR', { indices: true }),
        attributes: {
            POSITION: glb.accessor(base.position, 'VEC3', { bound: true }),
            NORMAL: glb.accessor(base.normal, 'VEC3'),
            TEXCOORD_0: glb.accessor(st, 'VEC2'),
        },
    };
    const mesh = {
        name: 'alias',
        primitives: [primitive],
        extras: {
            'quake.flags': flags,
            'quake.sync': sync,
            'quake.skins': skinMaterials,
            'quake.frames': groups,
            'quake.poses': poses.map((p) => p.name),
        },
    };
    const targets = poses.length - 1;
    if (targets) {
        mesh.weights = Array(targets).fill(0);
        mesh.extras.targetNames = poses.slice(1).map((p) => p.name);
        primitive.targets = poses.slice(1).map((p) => {
            const next = decodePose(p);
            return {
                POSITION: glb.accessor(diff(next.position, base.position), 'VEC3', { bound: true }),
                NORMAL: glb.accessor(diff(next.normal, base.normal), 'VEC3'),
            };
        });
    }
    glb.doc.meshes.push(mesh);
    const node = glb.node({ name: 'alias', mesh: 0 });
    if (targets) {
        glb.doc.animations = [];
        for (const clip of animations) {
            const time = [],
                weights = [];
            let t = 0;
            for (let k = 0; k <= clip.count; k++) {
                const index = clip.first + (k % clip.count);
                time.push(t);
                for (let w = 0; w < targets; w++) weights.push(Number(w === index - 1));
                t += poses[index].duration;
            }
            glb.doc.animations.push({
                name: clip.name,
                samplers: [
                    {
                        input: glb.accessor(time, 'SCALAR', { bound: true }),
                        output: glb.accessor(weights, 'SCALAR'),
                        interpolation: 'STEP',
                    },
                ],
                channels: [{ sampler: 0, target: { node, path: 'weights' } }],
            });
        }
    }
    return { summary, files: new Map([['.glb', glb.finish()]]) };
}

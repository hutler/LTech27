import { check } from './binary.mjs';

// Quake +X forward, +Y left, +Z up → glTF right-handed, forward -Z, up +Y.
export function spatial([x, y, z], units = 1) {
    return [-y / units, z / units, -x / units];
}
export function diff(a, b) {
    return a.map((v, i) => v - b[i]);
}
export function cross(a, b) {
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
}
export function dot(a, b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
export function unit(a) {
    const n = Math.hypot(...a);
    return n > 1e-12 ? a.map((v) => v / n) : [0, 1, 0];
}

export class Glb {
    constructor(name) {
        this.doc = {
            asset: { version: '2.0', generator: 'LTech27 Quake assets' },
            scene: 0,
            scenes: [{ name, nodes: [] }],
            nodes: [],
            meshes: [],
            materials: [],
            textures: [],
            images: [],
            samplers: [{ magFilter: 9728, minFilter: 9728, wrapS: 10497, wrapT: 10497 }],
            bufferViews: [],
            accessors: [],
        };
        this.parts = [];
        this.length = 0;
    }
    buffer(data, target) {
        const pad = (4 - (this.length % 4)) % 4;
        this.parts.push(Buffer.alloc(pad), data);
        this.length += pad;
        const index =
            this.doc.bufferViews.push({
                buffer: 0,
                byteOffset: this.length,
                byteLength: data.length,
                target,
            }) - 1;
        this.length += data.length;
        return index;
    }
    accessor(values, type, { indices = false, bound = false, target } = {}) {
        const components = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4 }[type];
        check(values.length && values.length % components === 0, 'Empty or incomplete GLB accessor');
        const bytes = Buffer.alloc(values.length * 4);
        const min = Array(components).fill(Infinity),
            max = Array(components).fill(-Infinity);
        for (let i = 0; i < values.length; i++) {
            const v = indices ? values[i] : Math.fround(values[i]);
            check(Number.isFinite(v), 'Non-finite GLB data');
            if (indices) bytes.writeUInt32LE(v, 4 * i);
            else bytes.writeFloatLE(v, 4 * i);
            const c = i % components;
            min[c] = Math.min(min[c], v);
            max[c] = Math.max(max[c], v);
        }
        const usage = target ?? (indices ? 34963 : type === 'SCALAR' ? undefined : 34962);
        return (
            this.doc.accessors.push({
                bufferView: this.buffer(bytes, usage),
                componentType: indices ? 5125 : 5126,
                count: values.length / components,
                type,
                min: bound ? min : undefined,
                max: bound ? max : undefined,
            }) - 1
        );
    }
    material(name, png, masked = false) {
        const image = this.doc.images.push({ name, mimeType: 'image/png', bufferView: this.buffer(png) }) - 1;
        const texture = this.doc.textures.push({ name, sampler: 0, source: image }) - 1;
        return (
            this.doc.materials.push({
                name,
                pbrMetallicRoughness: {
                    baseColorTexture: { index: texture },
                    metallicFactor: 0,
                    roughnessFactor: 1,
                },
                alphaMode: masked ? 'MASK' : undefined,
                alphaCutoff: masked ? 0.5 : undefined,
            }) - 1
        );
    }
    node(node) {
        const index = this.doc.nodes.push(node) - 1;
        this.doc.scenes[0].nodes.push(index);
        return index;
    }
    finish() {
        this.doc.buffers = [{ byteLength: this.length }];
        const json = Buffer.from(JSON.stringify(this.doc));
        const jsonSize = Math.ceil(json.length / 4) * 4,
            binSize = Math.ceil(this.length / 4) * 4;
        const out = Buffer.alloc(12 + 8 + jsonSize + 8 + binSize);
        out.write('glTF');
        out.writeUInt32LE(2, 4);
        out.writeUInt32LE(out.length, 8);
        out.writeUInt32LE(jsonSize, 12);
        out.write('JSON', 16);
        out.fill(32, 20, 20 + jsonSize);
        json.copy(out, 20);
        out.writeUInt32LE(binSize, 20 + jsonSize);
        out.write('BIN\0', 24 + jsonSize);
        Buffer.concat(this.parts, this.length).copy(out, 28 + jsonSize);
        return out;
    }
}

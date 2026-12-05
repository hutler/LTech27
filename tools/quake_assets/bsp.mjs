import { check, imageSize, indexedPng, nameAt, span } from './binary.mjs';
import { Glb, cross, diff, dot, spatial, unit } from './glb.mjs';

function entityList(bytes) {
    const text = bytes.toString('latin1').replace(/\0+$/, '');
    const token = /\s+|\/\/[^\n]*|"([^"]*)"|[{}]/gy;
    const result = [];
    let active = null,
        key = null;
    while (token.lastIndex < text.length) {
        const m = token.exec(text);
        check(m, 'Invalid BSP entity text');
        if (m[0].startsWith('//') || /^\s/.test(m[0])) continue;
        if (m[0] === '{') {
            check(!active, 'Nested entity');
            active = Object.create(null);
        } else if (m[0] === '}') {
            check(active && key === null, 'Incomplete entity');
            result.push(active);
            active = null;
        } else {
            check(active, 'Entity attribute outside braces');
            if (key === null) key = m[1];
            else {
                active[key] = m[1];
                key = null;
            }
        }
    }
    check(!active && key === null, 'Unclosed BSP entity');
    return result;
}

function vec(bytes, p) {
    const a = [bytes.readFloatLE(p), bytes.readFloatLE(p + 4), bytes.readFloatLE(p + 8)];
    check(a.every(Number.isFinite), 'Invalid BSP vector');
    return a;
}
function numericVector(text) {
    const a = text.trim().split(/\s+/).map(Number);
    check(a.length === 3 && a.every(Number.isFinite), 'Invalid entity coordinates');
    return a;
}
function rotation(entity) {
    let angles;
    if (entity.angles) angles = numericVector(entity.angles);
    else if (entity.angle) {
        const parsed = Number.parseFloat(entity.angle);
        const yaw = Number.isFinite(parsed) ? parsed : 0; // Quake maps sometimes contain non-numeric angle strings.
        angles = yaw === -1 ? [-90, 0, 0] : yaw === -2 ? [90, 0, 0] : [0, yaw, 0];
    } else return undefined;
    const mul = ([x, y, z, w], [a, b, c, d]) => [
        w * a + x * d + y * c - z * b,
        w * b + y * d + z * a - x * c,
        w * c + z * d + x * b - y * a,
        w * d - x * a - y * b - z * c,
    ];
    const [p, y, r] = angles.map((a) => (a * Math.PI) / 360);
    return mul(mul([0, Math.sin(y), 0, Math.cos(y)], [-Math.sin(p), 0, 0, Math.cos(p)]), [
        0,
        0,
        -Math.sin(r),
        Math.cos(r),
    ]);
}

// Pack the selected baked light style for every lit face. Reserve texel (0,0)
// for unlit/special surfaces that share a material with ordinary world faces.
class LightAtlas {
    width = 1024;
    x = 0;
    y = 2;
    rowHeight = 0;
    charts = [];
    add(f, coordinates, lighting) {
        const offset = f.readInt32LE(16);
        if (offset === -1) return null;
        const styles = [...f.subarray(12, 16)].filter((x) => x !== 255);
        check(offset >= 0 && styles.length > 0, 'Invalid face light styles');
        const low = [Infinity, Infinity],
            high = [-Infinity, -Infinity];
        for (const point of coordinates)
            for (let d = 0; d < 2; d++) {
                low[d] = Math.min(low[d], Math.floor(point[d] / 16));
                high[d] = Math.max(high[d], Math.ceil(point[d] / 16));
            }
        const w = high[0] - low[0] + 1,
            h = high[1] - low[1] + 1;
        const size = imageSize(w, h);
        const all = span(lighting, offset, size * styles.length, 'face light samples');
        const style = Math.max(0, styles.indexOf(0));
        if (this.x + w + 2 > this.width) {
            this.x = 0;
            this.y += this.rowHeight;
            this.rowHeight = 0;
        }
        check(w + 2 <= this.width && this.y + h + 2 <= 8192, 'BSP light atlas too large');
        const chart = {
            x: this.x + 1,
            y: this.y + 1,
            w,
            h,
            low,
            samples: all.subarray(style * size, (style + 1) * size),
        };
        this.charts.push(chart);
        this.x += w + 2;
        this.rowHeight = Math.max(this.rowHeight, h + 2);
        return chart;
    }
    get height() {
        return this.y + this.rowHeight;
    }
    texture(glb) {
        const pixels = Buffer.alloc(this.width * this.height, 255);
        for (const c of this.charts)
            for (let y = -1; y <= c.h; y++)
                for (let x = -1; x <= c.w; x++) {
                    const u = Math.min(c.w - 1, Math.max(0, x)),
                        v = Math.min(c.h - 1, Math.max(0, y));
                    pixels[(c.y + y) * this.width + c.x + x] = c.samples[v * c.w + u];
                }
        const grayscale = Buffer.from(Array.from({ length: 768 }, (_, i) => Math.floor(i / 3)));
        const png = indexedPng(this.width, this.height, pixels, grayscale);
        const image =
            glb.doc.images.push({ name: 'baked_light', mimeType: 'image/png', bufferView: glb.buffer(png) }) -
            1;
        const sampler =
            glb.doc.samplers.push({ magFilter: 9729, minFilter: 9729, wrapS: 33071, wrapT: 33071 }) - 1;
        return glb.doc.textures.push({ name: 'baked_light', source: image, sampler }) - 1;
    }
}

export function bsp(bytes, { palette, units = 32, build = false, bakedLighting = true } = {}) {
    check(bytes.length >= 124 && bytes.readInt32LE() === 29, 'Expected BSP version 29');
    const lumps = Array.from({ length: 15 }, (_, i) =>
        span(bytes, bytes.readInt32LE(4 + i * 8), bytes.readInt32LE(8 + i * 8), `BSP lump ${i}`),
    );
    const table = (i, stride) => {
        const data = lumps[i];
        check(data.length % stride === 0, `Truncated BSP table ${i}`);
        return (index) => span(data, index * stride, stride, `BSP table ${i} record ${index}`);
    };
    const plane = table(1, 20),
        vertex = table(3, 12),
        texinfo = table(6, 40),
        face = table(7, 20),
        edge = table(12, 4),
        surfedge = table(13, 4),
        model = table(14, 64);
    const mip = lumps[2],
        textures = [];
    const nm = mip.length ? mip.readInt32LE() : 0;
    check(nm >= 0 && nm <= 65536 && (!nm || 4 + 4 * nm <= mip.length), 'Invalid BSP texture count');
    for (let i = 0; i < nm; i++) {
        const p = mip.readInt32LE(4 + i * 4);
        if (p === -1) {
            textures.push(null);
            continue;
        }
        const m = span(mip, p, 40, 'miptex');
        const width = m.readUInt32LE(16),
            height = m.readUInt32LE(20),
            first = m.readUInt32LE(24);
        const size = imageSize(width, height);
        textures.push({
            name: nameAt(m, 0, 16),
            width,
            height,
            pixels: first ? span(mip, p + first, size, 'mip pixels') : null,
        });
    }
    const entities = entityList(lumps[0]);
    const modelCount = lumps[14].length / 64;
    check(modelCount > 0, 'Missing BSP world model');
    const glb = build ? new Glb('Quake BSP') : null,
        materials = new Map(),
        meshIds = [];
    const atlas = new LightAtlas(),
        lightUvs = [];
    let triangles = 0;
    for (let i = 0; i < modelCount; i++) {
        const record = model(i),
            start = record.readInt32LE(56),
            count = record.readInt32LE(60);
        check(
            start >= 0 && count >= 0 && start + count <= lumps[7].length / 20,
            'Invalid brush surface range',
        );
        const groups = new Map();
        for (let j = start; j < start + count; j++) {
            const f = face(j),
                first = f.readInt32LE(4),
                n = f.readUInt16LE(8);
            check(n >= 3 && first >= 0 && first + n <= lumps[13].length / 4, 'Invalid face edges');
            const info = texinfo(f.readUInt16LE(10)),
                textureId = info.readInt32LE(32);
            check(textureId >= 0 && textureId < textures.length, 'Invalid BSP texture index');
            const texture = textures[textureId];
            const s = vec(info, 0),
                t = vec(info, 16);
            const faceNormal = vec(plane(f.readUInt16LE(0)), 0).map((v) => (f.readInt16LE(2) ? -v : v));
            const points = [];
            for (let k = 0; k < n; k++) {
                const se = surfedge(first + k).readInt32LE(),
                    e = edge(Math.abs(se));
                points.push(vec(vertex(e.readUInt16LE(se < 0 ? 2 : 0)), 0));
            }
            const coordinates = points.map((pos) => [
                dot(pos, s) + info.readFloatLE(12),
                dot(pos, t) + info.readFloatLE(28),
            ]);
            const chart = bakedLighting ? atlas.add(f, coordinates, lumps[8]) : null;
            if (!groups.has(textureId))
                groups.set(textureId, { positions: [], normals: [], uv: [], uv1: [], indices: [] });
            const group = groups.get(textureId),
                base = group.positions.length / 3;
            if (build)
                for (const [k, pos] of points.entries()) {
                    const [u, v] = coordinates[k];
                    group.positions.push(...spatial(pos, units));
                    group.normals.push(...unit(spatial(faceNormal)));
                    group.uv.push(u / (texture?.width || 16), v / (texture?.height || 16));
                    if (bakedLighting)
                        group.uv1.push(
                            chart ? chart.x + u / 16 - chart.low[0] + 0.5 : 0.5,
                            chart ? chart.y + v / 16 - chart.low[1] + 0.5 : 0.5,
                        );
                }
            for (let k = 1; k + 1 < n; k++) {
                const orientation = dot(
                    cross(diff(points[k], points[0]), diff(points[k + 1], points[0])),
                    faceNormal,
                );
                if (Math.abs(orientation) < 1e-8) continue;
                if (build)
                    group.indices.push(
                        base,
                        base + (orientation > 0 ? k : k + 1),
                        base + (orientation > 0 ? k + 1 : k),
                    );
                triangles++;
            }
        }
        if (!build) continue;
        const primitives = [];
        for (const [id, g] of groups) {
            if (!g.indices.length) continue;
            const tex = textures[id];
            if (!materials.has(id)) {
                const mat = tex?.pixels
                    ? glb.material(tex.name, indexedPng(tex.width, tex.height, tex.pixels, palette))
                    : glb.doc.materials.push({
                          name: `missing_mip_${id}`,
                          pbrMetallicRoughness: { baseColorFactor: [1, 0, 1, 1], metallicFactor: 0 },
                      }) - 1;
                materials.set(id, mat);
            }
            const attributes = {
                POSITION: glb.accessor(g.positions, 'VEC3', { bound: true }),
                NORMAL: glb.accessor(g.normals, 'VEC3'),
                TEXCOORD_0: glb.accessor(g.uv, 'VEC2'),
            };
            if (bakedLighting) lightUvs.push({ attributes, uv: g.uv1 });
            primitives.push({
                material: materials.get(id),
                attributes,
                indices: glb.accessor(g.indices, 'SCALAR', { indices: true }),
            });
        }
        meshIds.push(
            primitives.length ? glb.doc.meshes.push({ name: `brush_${i}`, primitives }) - 1 : undefined,
        );
    }
    if (build) {
        if (atlas.charts.length) {
            const index = atlas.texture(glb);
            for (const m of glb.doc.materials) m.occlusionTexture = { index, texCoord: 1 };
            for (const { attributes, uv } of lightUvs) {
                for (let i = 0; i < uv.length; i += 2) {
                    uv[i] /= atlas.width;
                    uv[i + 1] /= atlas.height;
                }
                attributes.TEXCOORD_1 = glb.accessor(uv, 'VEC2');
            }
        }
        const referenced = new Set();
        for (const [i, e] of entities.entries()) {
            const brush =
                e.classname === 'worldspawn'
                    ? 0
                    : /^\*\d+$/.test(e.model || '')
                      ? Number(e.model.slice(1))
                      : undefined;
            if (brush !== undefined) {
                check(brush < modelCount, 'Invalid entity brush model');
                referenced.add(brush);
            }
            const extras = Object.fromEntries(Object.entries(e).map(([k, v]) => ['quake.' + k, v]));
            glb.node({
                name: `${e.classname || 'entity'}_${i}`,
                mesh: meshIds[brush],
                extras,
                translation: e.origin ? spatial(numericVector(e.origin), units) : undefined,
                // Brush geometry is already in its compiled orientation. A door's angle describes movement.
                rotation: brush === undefined ? rotation(e) : undefined,
            });
        }
        for (let i = 0; i < meshIds.length; i++)
            if (!referenced.has(i) && meshIds[i] !== undefined)
                glb.node({ name: `brush_${i}`, mesh: meshIds[i] });
    }
    const summary = {
        format: 'BSP29',
        models: modelCount,
        faces: lumps[7].length / 20,
        triangles,
        textures: nm,
        entities: entities.length,
        lightmappedFaces: atlas.charts.length,
        missingTextures: textures.filter((t) => !t?.pixels).length,
    };
    return { summary, files: build ? new Map([['.glb', glb.finish()]]) : undefined };
}

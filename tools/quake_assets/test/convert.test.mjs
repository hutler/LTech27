import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import path from 'node:path';
import os from 'node:os';
import { inflateSync } from 'node:zlib';
import { pakEntries } from '../binary.mjs';
import { bsp } from '../bsp.mjs';
import { mdl } from '../mdl.mjs';
import { wav } from '../media.mjs';
import { run } from '../quake-assets.mjs';
import { makePak, tinyPak } from './fixtures.mjs';

const entries = pakEntries(tinyPak()),
    options = { build: true, palette: entries.get('gfx/palette.lmp'), units: 32 };
function glb(bytes) {
    assert.equal(bytes.toString('ascii', 0, 4), 'glTF');
    assert.equal(bytes.readUInt32LE(8), bytes.length);
    const size = bytes.readUInt32LE(12),
        doc = JSON.parse(bytes.toString('utf8', 20, 20 + size));
    const bin = bytes.subarray(28 + size);
    const view = (i) => {
        const b = doc.bufferViews[i];
        return bin.subarray(b.byteOffset, b.byteOffset + b.byteLength);
    };
    function values(index) {
        const a = doc.accessors[index],
            v = view(a.bufferView);
        const count = a.count * { VEC2: 2, VEC3: 3, VEC4: 4, SCALAR: 1 }[a.type];
        return Array.from({ length: count }, (_, i) =>
            a.componentType === 5125 ? v.readUInt32LE(4 * i) : v.readFloatLE(4 * i),
        );
    }
    return { doc, view, values };
}
function png(bytes) {
    const chunks = new Map();
    for (let i = 8; i < bytes.length;) {
        const n = bytes.readUInt32BE(i);
        chunks.set(bytes.toString('ascii', i + 4, i + 8), bytes.subarray(i + 8, i + 8 + n));
        i += 12 + n;
    }
    return { palette: chunks.get('PLTE'), alpha: chunks.get('tRNS'), rows: inflateSync(chunks.get('IDAT')) };
}

test('BSP signed edges, metric coordinates, UVs, winding, light atlas and entity placement', () => {
    const result = bsp(entries.get('maps/floor.bsp'), options);
    assert.equal(result.summary.triangles, 1);
    const { doc, view, values } = glb(result.files.get('.glb'));
    const prim = doc.meshes[0].primitives[0],
        attrs = prim.attributes;
    assert.deepEqual(
        values(attrs.POSITION).map((v) => v + 0),
        [0, 0, 0, 0, 0, -1, -1, 0, 0],
    );
    assert.deepEqual(
        values(attrs.NORMAL).map((v) => v + 0),
        [0, 1, 0, 0, 1, 0, 0, 1, 0],
    );
    assert.deepEqual(values(prim.indices), [0, 1, 2]);
    assert.deepEqual(values(attrs.TEXCOORD_0), [0, 0, 2, 0, 0, 2]);
    assert.deepEqual(doc.nodes[1].translation, [-2, 3, -1]);
    assert.equal(doc.nodes[1].extras['quake.classname'], 'info_player_start');
    const light = doc.materials[0].occlusionTexture;
    assert.equal(light.texCoord, 1);
    const texture = png(view(doc.images[doc.textures[light.index].source].bufferView));
    assert.equal(texture.rows[3 * 1025 + 2], 1);
    assert.equal(texture.rows[5 * 1025 + 4], 9);
    assert.deepEqual(png(view(doc.images[0].bufferView)).palette, options.palette);
});

test('dynamic BSP lighting keeps the base texture and skips the baked atlas and its UVs', () => {
    const result = bsp(entries.get('maps/floor.bsp'), { ...options, bakedLighting: false });
    const { doc } = glb(result.files.get('.glb'));
    assert.equal(result.summary.lightmappedFaces, 0);
    assert.equal(doc.textures.length, 1);
    assert.ok(doc.materials[0].pbrMetallicRoughness.baseColorTexture);
    assert.equal(doc.materials[0].occlusionTexture, undefined);
    const attrs = doc.meshes[0].primitives[0].attributes;
    assert.ok('TEXCOORD_0' in attrs);
    assert.ok(!('TEXCOORD_1' in attrs));
});

test('MDL seam split, two skin images, grouped frames and displacement/morph weights', () => {
    const result = mdl(entries.get('progs/bot.mdl'), options);
    assert.equal(result.summary.skinImages, 2);
    assert.deepEqual(result.summary.clips, ['idle', 'move']);
    const { doc, values } = glb(result.files.get('.glb'));
    const prim = doc.meshes[0].primitives[0];
    assert.equal(doc.accessors[prim.attributes.POSITION].count, 5);
    assert(values(prim.attributes.TEXCOORD_0).includes(0.5625));
    assert.equal(prim.targets.length, 2);
    assert(values(prim.targets[1].POSITION).includes(20 / 32));
    const take = doc.animations[1].samplers[0];
    assert.deepEqual(
        values(take.input).map((t) => Math.round(t * 100)),
        [0, 10, 25],
    );
    assert.deepEqual(values(take.output), [1, 0, 0, 1, 1, 0]);
    assert.equal(take.interpolation, 'STEP');
});

test('archive conversion, sprite anchors, HUD palette, PCM and output rollback', async (t) => {
    const tmp = await fs.mkdtemp(path.join(os.tmpdir(), 'ltech-quake-'));
    t.after(() => fs.rm(tmp, { recursive: true, force: true }));
    const source = path.join(tmp, 'test.pak'),
        out = path.join(tmp, 'assets');
    await fs.writeFile(source, tinyPak());
    const inspect = await run(['inspect', source]);
    assert.equal(inspect.assets.length, 7);
    await run(['convert', source, out]);
    const read = (n) => fs.readFile(path.join(out, n));
    const sprite = JSON.parse(await read('progs/spark.spr/sprite.json'));
    assert.equal(sprite.groups[0][1].left, -2);
    assert(Math.abs(sprite.groups[0][1].seconds - 0.2) < 0.00001);
    const icon = png(await read('gfx.wad/icon.png'));
    assert.equal(icon.alpha[255], 0);
    assert.deepEqual([...icon.rows], [0, 0, 1, 0, 2, 255]);
    assert.deepEqual(await read('sound/beep.wav'), entries.get('sound/beep.wav'));
    await assert.rejects(run(['convert', source, out]), /exists/);
    const failed = path.join(tmp, 'broken');
    await assert.rejects(run(['convert', source, failed, 'maps/floor.bsp', 'maps/missing.bsp']), /Missing/);
    assert.deepEqual((await fs.readdir(tmp)).sort(), ['assets', 'test.pak']);
    const clipped = Buffer.from(entries.get('sound/beep.wav'));
    clipped.writeUInt32LE(5000, 40);
    assert.throws(() => wav(clipped, options), /range/);
});

test('invalid archive and model offsets are rejected before writes', () => {
    assert.throws(() => pakEntries(makePak([['../outside', Buffer.alloc(1)]])), /Invalid asset path/);
    assert.throws(() => pakEntries(makePak([['NUL.bin', Buffer.alloc(1)]])), /Invalid asset path/);
    assert.throws(() => pakEntries(tinyPak().subarray(0, 120)), /range/);
    assert.throws(() => mdl(entries.get('progs/bot.mdl').subarray(0, 90)), /range/);
    assert.throws(() => bsp(entries.get('maps/floor.bsp').subarray(0, 200)), /range/);
});

test('optional invalid RIFF LIST can be dropped after complete PCM samples', () => {
    const clean = entries.get('sound/beep.wav');
    const trailing = Buffer.from('LIST\xff\xff\xff\x7f', 'latin1');
    const bytes = Buffer.concat([clean, trailing]);
    bytes.writeUInt32LE(bytes.length - 8, 4);
    const result = wav(bytes, options);
    assert.equal(result.summary.droppedInvalidList, true);
    assert.deepEqual(result.files.get(''), clean);
});

import fs from 'node:fs/promises';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const ints = (...v) => {
    const b = Buffer.alloc(4 * v.length);
    v.forEach((x, i) => b.writeInt32LE(x, 4 * i));
    return b;
};
const floats = (...v) => {
    const b = Buffer.alloc(4 * v.length);
    v.forEach((x, i) => b.writeFloatLE(x, 4 * i));
    return b;
};
const shorts = (...v) => {
    const b = Buffer.alloc(2 * v.length);
    v.forEach((x, i) => b.writeUInt16LE(x, 2 * i));
    return b;
};
const name = (v, n) => {
    const b = Buffer.alloc(n);
    b.write(v);
    return b;
};
const join = (...b) => Buffer.concat(b);

export function makePak(entries) {
    let offset = 12;
    const data = [],
        rows = [];
    for (const [file, bytes] of entries) {
        rows.push(join(name(file, 56), ints(offset, bytes.length)));
        data.push(bytes);
        offset += bytes.length;
    }
    return join(Buffer.from('PACK'), ints(offset, rows.length * 64), ...data, ...rows);
}

function map() {
    const lumps = Array.from({ length: 15 }, () => Buffer.alloc(0));
    lumps[0] = Buffer.from(
        '{\n"classname" "worldspawn"\n}\n{\n"classname" "info_player_start"\n"origin" "32 64 96"\n"angle" "90"\n}\n\0',
    );
    lumps[1] = join(floats(0, 0, 1, 0), ints(2));
    const mip = join(name('test', 16), ints(16, 16, 40, 296, 360, 376), Buffer.alloc(340, 17));
    lumps[2] = join(ints(1, 8), mip);
    lumps[3] = floats(0, 0, 0, 32, 0, 0, 0, 32, 0);
    lumps[6] = join(floats(1, 0, 0, 0, 0, 1, 0, 0), ints(0, 0));
    lumps[7] = join(shorts(0, 0), ints(0), shorts(3, 0), Buffer.from([0, 255, 255, 255]), ints(0));
    lumps[8] = Buffer.from([1, 2, 3, 4, 5, 6, 7, 8, 9]);
    lumps[12] = shorts(0, 0, 1, 0, 1, 2, 2, 0);
    lumps[13] = ints(-1, 2, 3);
    lumps[14] = join(floats(0, 0, 0, 32, 32, 0, 0, 0, 0), ints(0, 0, 0, 0, 0, 0, 1));
    let offset = 124;
    const ranges = lumps.map((l) => {
        const out = ints(offset, l.length);
        offset += l.length;
        return out;
    });
    return join(ints(29), ...ranges, ...lumps);
}

function alias() {
    const frame = (label, z) =>
        join(
            Buffer.alloc(8),
            name(label, 16),
            Buffer.from([0, 0, 0, 0, 32, 0, 0, 0, 0, 32, z, 0, 16, 16, 16, 0]),
        );
    return join(
        Buffer.from('IDPO'),
        ints(6),
        floats(1, 1, 1, 0, 0, 0, 32, 0, 0, 0),
        ints(1, 8, 8, 4, 2, 2, 0, 0),
        floats(1),
        ints(1, 2),
        floats(0.1, 0.3),
        Buffer.alloc(64, 2),
        Buffer.alloc(64, 17),
        ints(32, 0, 0, 0, 3, 0, 0, 0, 3, 0, 3, 3),
        ints(1, 2, 1, 0, 0, 3, 1, 0),
        ints(0),
        frame('idle1', 0),
        ints(1, 2),
        Buffer.alloc(8),
        floats(0.1, 0.25),
        frame('move1', 10),
        frame('move2', 20),
    );
}

export function tinyPak() {
    const pic = join(ints(2, 2), Buffer.from([0, 1, 2, 255]));
    const wad = join(
        Buffer.from('WAD2'),
        ints(1, 12 + pic.length),
        pic,
        ints(12, pic.length, pic.length),
        Buffer.from([66, 0, 0, 0]),
        name('icon', 16),
    );
    const spriteFrame = (origin, px) => join(ints(origin, 2, 2, 2), Buffer.from(px));
    const sprite = join(
        Buffer.from('IDSP'),
        ints(1, 2),
        floats(2),
        ints(2, 2, 1),
        floats(0),
        ints(0, 1, 2),
        floats(0.1, 0.3),
        spriteFrame(-1, [1, 2, 3, 255]),
        spriteFrame(-2, [4, 5, 6, 255]),
    );
    const audio = join(
        Buffer.from('RIFF'),
        ints(40),
        Buffer.from('WAVEfmt '),
        ints(16),
        shorts(1, 1),
        ints(8000, 8000),
        shorts(1, 8),
        Buffer.from('data'),
        ints(4),
        Buffer.from([0, 88, 135, 255]),
    );
    const palette = Buffer.from(Array.from({ length: 768 }, (_, i) => (i * 31) % 256));
    return makePak([
        ['maps/floor.bsp', map()],
        ['progs/bot.mdl', alias()],
        ['progs/spark.spr', sprite],
        ['gfx/face.lmp', pic],
        ['gfx.wad', wad],
        ['sound/beep.wav', audio],
        ['gfx/palette.lmp', palette],
    ]);
}

if (process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href) {
    await fs.writeFile(process.argv[2], tinyPak(), { flag: 'wx' });
}

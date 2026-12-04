import { Reader, assetPath, check, imageSize, indexedPng, nameAt, span } from './binary.mjs';
import { intervals } from './mdl.mjs';

function qpic(data) {
    const header = span(data, 0, 8, 'qpic header');
    const width = header.readInt32LE(),
        height = header.readInt32LE(4);
    return { width, height, pixels: span(data, 8, imageSize(width, height), 'qpic pixels') };
}

export function lmp(data, { palette, build, name }) {
    if (name === 'gfx/palette.lmp') {
        check(data.length === 768, 'Expected 256 palette entries');
        return {
            summary: { format: 'palette', colors: 256 },
            files: build
                ? new Map([
                      [
                          '.png',
                          indexedPng(16, 16, Buffer.from(Array.from({ length: 256 }, (_, i) => i)), data),
                      ],
                  ])
                : undefined,
        };
    }
    if (name === 'gfx/colormap.lmp' || name === 'gfx/vidmodes.lmp' || name === 'gfx/pop.lmp')
        return { summary: { format: 'lookup', bytes: data.length } };
    const { width, height, pixels } = qpic(data);
    return {
        summary: { format: 'qpic', width, height },
        files: build ? new Map([['.png', indexedPng(width, height, pixels, palette, 255)]]) : undefined,
    };
}

export function wad(bytes, { palette, build }) {
    const r = new Reader(bytes);
    check(r.take(4).toString() === 'WAD2', 'Expected WAD2');
    const n = r.count(),
        dir = span(bytes, r.int(), n * 32, 'WAD directory'),
        files = new Map(),
        ignored = [];
    let pictures = 0;
    for (let i = 0; i < n; i++) {
        const row = dir.subarray(i * 32, i * 32 + 32),
            name = assetPath(nameAt(row, 16, 16));
        check(!name.includes('/'), 'Unexpected WAD lump path');
        const data = span(bytes, row.readInt32LE(0), row.readInt32LE(4), 'WAD lump');
        const type = row[12];
        if (row[13]) {
            ignored.push({ name, reason: 'compressed' });
            continue;
        }
        let image,
            transparent = 255;
        if (name === 'conchars' && data.length === 128 * 128) {
            image = { width: 128, height: 128, pixels: data };
            transparent = 0;
        } else if (type === 66) image = qpic(data);
        else if (type === 68) {
            const mip = span(data, 0, 40, 'WAD miptex');
            const width = mip.readUInt32LE(16),
                height = mip.readUInt32LE(20);
            image = {
                width,
                height,
                pixels: span(data, mip.readUInt32LE(24), imageSize(width, height), 'WAD mip'),
            };
            transparent = -1;
        } else {
            ignored.push({ name, type });
            continue;
        }
        pictures++;
        if (build) {
            const key = `/${name}.png`;
            check(!files.has(key), `Duplicate WAD picture ${name}`);
            files.set(key, indexedPng(image.width, image.height, image.pixels, palette, transparent));
        }
    }
    return { summary: { format: 'WAD2', lumps: n, pictures, ignored }, files: build ? files : undefined };
}

export function spr(bytes, { palette, build, units = 32 }) {
    const r = new Reader(bytes);
    check(r.take(4).toString() === 'IDSP' && r.int() === 1, 'Expected IDSP version 1');
    const type = r.int(),
        radius = r.float(),
        width = r.count(8192),
        height = r.count(8192),
        count = r.count(4096);
    const beamLength = r.float(),
        sync = r.int(),
        groups = [],
        files = new Map();
    let pictures = 0;
    for (let i = 0; i < count; i++) {
        const grouped = r.int();
        check(grouped === 0 || grouped === 1, 'Invalid SPR frame type');
        const times = grouped ? intervals(r, r.count(4096)) : [null];
        const frames = [];
        for (const seconds of times) {
            const left = r.int(),
                top = r.int(),
                w = r.count(8192),
                h = r.count(8192);
            const pixels = r.take(imageSize(w, h));
            const file = `frame-${String(pictures++).padStart(3, '0')}.png`;
            frames.push({ file, seconds, width: w, height: h, left, top });
            if (build) files.set('/' + file, indexedPng(w, h, pixels, palette, 255));
        }
        groups.push(frames);
    }
    if (build)
        files.set(
            '/sprite.json',
            Buffer.from(
                JSON.stringify(
                    {
                        version: 1,
                        type,
                        radius,
                        width,
                        height,
                        beamLength,
                        sync,
                        unitsPerMeter: units,
                        groups,
                    },
                    null,
                    2,
                ),
            ),
        );
    return {
        summary: { format: 'SPR1', type, frames: count, pictures, width, height },
        files: build ? files : undefined,
    };
}

export function wav(bytes, { build }) {
    check(
        bytes.length >= 12 &&
            bytes.toString('ascii', 0, 4) === 'RIFF' &&
            bytes.toString('ascii', 8, 12) === 'WAVE',
        'Expected RIFF/WAVE',
    );
    const end = bytes.readUInt32LE(4) + 8;
    check(end <= bytes.length, 'Truncated RIFF');
    let channels, rate, bits, samples, invalidTrailer;
    for (let p = 12; p + 8 <= end;) {
        const name = bytes.toString('ascii', p, p + 4),
            n = bytes.readUInt32LE(p + 4);
        // Some original effects end in a malformed LIST after complete PCM samples.
        // Drop just that optional trailer and update RIFF's enclosing size.
        if (name === 'LIST' && n > end - p - 8 && channels && samples !== undefined) {
            invalidTrailer = p;
            break;
        }
        const chunk = span(bytes.subarray(0, end), p + 8, n, 'WAVE ' + name);
        if (name === 'fmt ') {
            check(n >= 16 && chunk.readUInt16LE(0) === 1, 'Expected PCM audio');
            channels = chunk.readUInt16LE(2);
            rate = chunk.readUInt32LE(4);
            bits = chunk.readUInt16LE(14);
        }
        if (name === 'data') samples = n;
        p += 8 + n + (n % 2);
    }
    check(channels && rate && bits && samples !== undefined, 'Incomplete WAVE');
    let output = bytes;
    if (build && invalidTrailer) {
        output = Buffer.from(bytes.subarray(0, invalidTrailer));
        output.writeUInt32LE(output.length - 8, 4);
    }
    return {
        summary: {
            format: 'PCM',
            channels,
            rate,
            bits,
            seconds: (samples * 8) / (channels * rate * bits),
            droppedInvalidList: invalidTrailer ? true : undefined,
        },
        files: build ? new Map([['', output]]) : undefined,
    };
}

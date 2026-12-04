import { deflateSync } from 'node:zlib';

export function check(value, message) {
    if (!value) throw new Error(message);
}

export function span(bytes, offset, length, label) {
    check(
        Number.isSafeInteger(offset) &&
            Number.isSafeInteger(length) &&
            offset >= 0 &&
            length >= 0 &&
            offset <= bytes.length &&
            length <= bytes.length - offset,
        `Invalid range for ${label}`,
    );
    return bytes.subarray(offset, offset + length);
}

export function nameAt(bytes, offset, length) {
    const field = span(bytes, offset, length, 'name');
    const end = field.indexOf(0);
    return field.toString('latin1', 0, end < 0 ? field.length : end);
}

export function assetPath(value) {
    const parts = value.toLowerCase().split('/');
    for (const part of parts) {
        check(
            part &&
                part !== '.' &&
                part !== '..' &&
                !/[<>:"\\|?*\x00-\x1f]/.test(part) &&
                !/[. ]$/.test(part) &&
                !/^(con|prn|aux|nul|com[1-9]|lpt[1-9])([.]|$)/i.test(part),
            `Invalid asset path: ${value}`,
        );
    }
    return parts.join('/');
}

export function pakEntries(bytes) {
    check(bytes.length >= 12 && bytes.toString('ascii', 0, 4) === 'PACK', 'Expected a Quake PACK archive');
    const directory = span(bytes, bytes.readInt32LE(4), bytes.readInt32LE(8), 'PAK directory');
    check(directory.length % 64 === 0, 'Truncated PAK directory');
    const entries = new Map();
    for (let p = 0; p < directory.length; p += 64) {
        const path = assetPath(nameAt(directory, p, 56));
        check(!entries.has(path), `Duplicate PAK entry: ${path}`);
        entries.set(path, span(bytes, directory.readInt32LE(p + 56), directory.readInt32LE(p + 60), path));
    }
    return entries;
}

export class Reader {
    constructor(bytes) {
        this.bytes = bytes;
        this.offset = 0;
    }
    take(size) {
        const data = span(this.bytes, this.offset, size, 'record');
        this.offset += size;
        return data;
    }
    int() {
        return this.take(4).readInt32LE();
    }
    float() {
        const value = this.take(4).readFloatLE();
        check(Number.isFinite(value), 'Invalid float');
        return value;
    }
    vec3() {
        return [this.float(), this.float(), this.float()];
    }
    count(max = 65535) {
        const n = this.int();
        check(n > 0 && n <= max, `Invalid count: ${n}`);
        return n;
    }
}

const crcTable = Uint32Array.from({ length: 256 }, (_, value) => {
    for (let b = 0; b < 8; b++) value = (value >>> 1) ^ (value & 1 && 0xedb88320);
    return value;
});

function chunk(type, payload) {
    const out = Buffer.alloc(12 + payload.length);
    out.writeUInt32BE(payload.length);
    out.write(type, 4);
    payload.copy(out, 8);
    let crc = 0xffffffff;
    for (let i = 4; i < out.length - 4; i++) crc = crcTable[(crc ^ out[i]) & 255] ^ (crc >>> 8);
    out.writeUInt32BE((crc ^ 0xffffffff) >>> 0, out.length - 4);
    return out;
}

export function imageSize(width, height) {
    check(
        Number.isInteger(width) &&
            width > 0 &&
            width <= 8192 &&
            Number.isInteger(height) &&
            height > 0 &&
            height <= 8192 &&
            width * height <= 16777216,
        'Invalid image dimensions',
    );
    return width * height;
}

// Keep the source indices: PNG's PLTE/tRNS chunks carry the original palette and transparent index.
export function indexedPng(width, height, pixels, palette, transparent = -1) {
    check(
        pixels.length === imageSize(width, height) && palette?.length === 768,
        'Image or palette size mismatch',
    );
    const header = Buffer.alloc(13);
    header.writeUInt32BE(width);
    header.writeUInt32BE(height, 4);
    header[8] = 8;
    header[9] = 3;
    const rows = Buffer.alloc((width + 1) * height);
    for (let y = 0; y < height; y++) pixels.copy(rows, y * (width + 1) + 1, y * width, (y + 1) * width);
    const chunks = [Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', header), chunk('PLTE', palette)];
    if (transparent >= 0) {
        const alpha = Buffer.alloc(transparent + 1, 255);
        alpha[transparent] = 0;
        chunks.push(chunk('tRNS', alpha));
    }
    return Buffer.concat([...chunks, chunk('IDAT', deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]);
}

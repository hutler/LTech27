#!/usr/bin/env node
import fs from 'node:fs/promises';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { check, pakEntries, assetPath } from './binary.mjs';
import { bsp } from './bsp.mjs';
import { mdl } from './mdl.mjs';
import { spr, wad, lmp, wav } from './media.mjs';

const formats = new Map(
    Object.entries({ '.bsp': bsp, '.mdl': mdl, '.spr': spr, '.wad': wad, '.lmp': lmp, '.wav': wav }),
);
const usage = `node quake-assets.mjs inspect <pak> [entry ...]
node quake-assets.mjs convert <pak> <new-output-directory> [entry ...] [--units-per-meter N] [--palette palette.lmp] [--no-lightmap-for entry.bsp]`;

export async function run(argv) {
    const [mode, pak, ...args] = argv;
    check((mode === 'inspect' || mode === 'convert') && pak, usage);
    const build = mode === 'convert';
    const destination = build ? args.shift() : null;
    check(!build || (destination && !destination.startsWith('--')), usage);
    const selected = [];
    const dynamicMaps = new Set();
    let units = 32,
        externalPalette;
    for (let i = 0; i < args.length; i++) {
        const arg = args[i];
        if (arg === '--units-per-meter') {
            units = Number(args[++i]);
            check(units > 0 && Number.isFinite(units), 'Invalid units per meter');
        } else if (arg === '--no-lightmap-for') {
            const name = assetPath(args[++i] || '');
            check(path.extname(name) === '.bsp', 'Expected a BSP entry');
            dynamicMaps.add(name);
        } else if (arg === '--palette') {
            check(args[i + 1], 'Expected palette path');
            externalPalette = await fs.readFile(args[++i]);
        } else {
            check(!arg.startsWith('--'), `Unknown option: ${arg}`);
            selected.push(assetPath(arg));
        }
    }
    const entries = pakEntries(await fs.readFile(pak));
    const palette = externalPalette ?? entries.get('gfx/palette.lmp');
    const names = selected.length
        ? [...new Set(selected)]
        : [...entries.keys()].filter((k) => formats.has(path.extname(k))).sort();
    let stage;
    try {
        if (build) {
            const out = path.resolve(destination);
            try {
                await fs.lstat(out);
                throw new Error(`Output directory exists: ${out}`);
            } catch (e) {
                if (e.code !== 'ENOENT') throw e;
            }
            await fs.mkdir(path.dirname(out), { recursive: true });
            stage = await fs.mkdtemp(out + '.tmp-');
        }
        const assets = [];
        for (const name of names) {
            const parse = formats.get(path.extname(name)),
                data = entries.get(name);
            check(parse && data, `Missing or unsupported PAK entry: ${name}`);
            try {
                const { summary, files } = parse(data, { palette, units, build, name, bakedLighting: !dynamicMaps.has(name) });
                const outputs = [];
                if (files)
                    for (const [suffix, bytes] of files) {
                        const relative = name + suffix,
                            target = path.join(stage, relative);
                        await fs.mkdir(path.dirname(target), { recursive: true });
                        await fs.writeFile(target, bytes, { flag: 'wx' });
                        outputs.push(relative);
                    }
                assets.push({ entry: name, ...summary, ...(build ? { outputs } : {}) });
            } catch (e) {
                throw new Error(`${name}: ${e.message}`, { cause: e });
            }
        }
        const report = { pak: path.basename(pak), entries: entries.size, unitsPerMeter: units, assets };
        if (build) {
            await fs.writeFile(path.join(stage, 'catalog.json'), JSON.stringify(report, null, 2) + '\n');
            await fs.rename(stage, path.resolve(destination));
            stage = null;
        }
        return report;
    } finally {
        if (stage) await fs.rm(stage, { recursive: true, force: true });
    }
}

if (process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href) {
    if (process.argv[2] === '--help') console.log(usage);
    else
        try {
            const report = await run(process.argv.slice(2));
            console.log(
                process.argv[2] === 'inspect'
                    ? JSON.stringify(report, null, 2)
                    : `Processed ${report.assets.length} entries, wrote ${report.assets.reduce((n, a) => n + a.outputs.length, 0)} files plus catalog.json.`,
            );
        } catch (e) {
            console.error(e.message);
            process.exitCode = 1;
        }
}

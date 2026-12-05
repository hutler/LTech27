#!/usr/bin/env node
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { pakEntries } from './binary.mjs';
import { run } from './quake-assets.mjs';

const [input, editorArg, out, mode] = process.argv.slice(2);
if (!input || !editorArg || !out)
    throw new Error('Usage: node prepare-episode.mjs <pak0.pak> <Editor.exe> <content>');
const editor = path.resolve(editorArg);
const content = path.resolve(out);
const libre = mode === '--librequake';
const levels = libre ? ['e1m1'] : ['start', ...Array.from({ length: 8 }, (_, i) => 'e1m' + (i + 1))];
const data = await fs.readFile(input);
const src = path.dirname(path.resolve(input));
const provenance = libre ? JSON.parse(await fs.readFile(path.join(src, 'sources.json'), 'utf8')) : null;
if (libre) assert.equal(createHash('sha256').update(data).digest('hex'), provenance.packSha256);
const archive = pakEntries(data);
const maps = levels.map((level) => 'maps/' + level + '.bsp');
const models = [...archive.keys()]
    .filter((name) => /^(?:progs\/[^/]+\.mdl|maps\/b_[^/]+\.bsp)$/.test(name))
    .sort();
const sounds = [...archive.keys()]
    .filter((name) => name.startsWith('sound/') && name.endsWith('.wav'))
    .sort();
const sprites = [...archive.keys()]
    .filter((name) => name.startsWith('progs/') && name.endsWith('.spr'))
    .sort();
for (const name of maps) assert(archive.has(name), 'Episode map missing: ' + name);
await fs.mkdir(content, { recursive: true });
const stage = await fs.mkdtemp(path.join(content, '.visual-cook-'));
const ready = path.join(stage, 'visual');
const interim = path.join(stage, 'converted');
const backup = path.join(stage, 'previous');
const destination = path.join(content, 'visual');
async function importScene(name, source, destination) {
    const args = ['--import-quake-glb', source, destination];
    let counts;
    for (let attempt = 1; attempt <= 3; ++attempt) {
        const p = spawnSync(editor, args, {
            cwd: stage,
            encoding: 'utf8',
            windowsHide: true,
            timeout: 120000,
        });
        if (p.error) throw p.error;
        counts = /Imported meshes=[^\r\n]*/.exec(p.stdout)?.[0];
        if (p.status === 0 && counts) break;
        const detail = `${name}: editor exit ${p.status}, ${p.stderr || p.stdout || 'no import report'}`;
        if (attempt === 3) throw new Error(detail);
        console.warn(detail + ' (retrying)');
    }
    if (!(await fs.stat(destination)).size) throw new Error('Empty scene ' + name);
    console.log(name, counts);
    return counts;
}
let movedOld = false;
try {
    const records = await run([
        'convert',
        input,
        interim,
        '--no-lightmap-for', 'maps/e1m1.bsp',
        ...maps,
        ...models,
        ...sounds,
        ...sprites,
        'gfx.wad',
    ]);
    // uv tool install gives Strata its own Python environment. Allow a regular venv as well.
    let strataPython = process.env.STRATA_PYTHON;
    if (!strataPython) {
        const uv = spawnSync('uv', ['tool', 'dir'], { encoding: 'utf8', windowsHide: true });
        const python = uv.status === 0 && path.join(uv.stdout.trim(), 'strata-material',
            process.platform === 'win32' ? 'Scripts/python.exe' : 'bin/python');
        strataPython = python && (await fs.stat(python).catch(() => null))?.isFile()
            ? python : process.platform === 'win32' ? 'python' : 'python3';
    }
    const adapter = fileURLToPath(new URL('./strata_e1m1.py', import.meta.url));
    const pbr = spawnSync(strataPython, [adapter, interim, path.join(ready, 'strata', 'e1m1'),
        '--surfaces', path.join(ready, 'surfaces', 'e1m1'), ...(libre ? ['--all-models'] : [])],
        { windowsHide: true, stdio: 'inherit' });
    if (pbr.error || pbr.status !== 0)
        throw new Error('E1M1 PBR bake failed. Set STRATA_PYTHON to the Python interpreter with strata-material installed.', {cause: pbr.error});
    for (const dir of ['maps', 'models', 'audio', 'hud'])
        await fs.mkdir(path.join(ready, dir), { recursive: true });
    const report = {
        version: 1,
        sourceSha256: createHash('sha256').update(data).digest('hex'),
        levels,
        assets: [],
    };
    for (const record of records.assets) {
        const name = record.entry;
        if (record.format === 'PCM') {
            const dest = path.join(ready, 'audio', name.slice('sound/'.length));
            await fs.mkdir(path.dirname(dest), { recursive: true });
            await fs.copyFile(path.join(interim, name), dest);
        } else if (record.format === 'WAD2') {
            for (const image of record.outputs)
                await fs.copyFile(path.join(interim, image), path.join(ready, 'hud', path.basename(image)));
        } else if (record.format === 'SPR1') {
            const dest = path.join(ready, 'sprites', path.basename(name, '.spr'));
            await fs.mkdir(dest, { recursive: true });
            for (const output of record.outputs)
                await fs.copyFile(path.join(interim, output), path.join(dest, path.basename(output)));
        } else {
            const group = maps.includes(name) ? 'maps' : 'models';
            const file = path.basename(name, path.extname(name)) + '.wiscene';
            const counts = await importScene(name, path.join(interim, name + '.glb'), path.join(ready, group, file));
            report.assets.push({
                file: group + '/' + file,
                source: name,
                triangles: record.triangles,
                poses: record.poses,
                counts,
            });
        }
    }
    const monsters = fileURLToPath(new URL('../../game/quake/monsters/', import.meta.url));
    const footsteps = fileURLToPath(new URL('../../game/quake/footsteps/', import.meta.url));
    await fs.cp(footsteps, path.join(ready, 'audio', 'footsteps'), {recursive: true});
    const impacts = fileURLToPath(new URL('../../game/quake/impacts/', import.meta.url));
    await fs.cp(impacts, path.join(ready, 'audio', 'impacts'), {recursive: true});
    if (libre) {
        const track = await fs.readFile(path.join(src, 'track06.ogg'));
        assert.equal(createHash('sha256').update(track).digest('hex'), provenance.music.sha256);
        await fs.mkdir(path.join(ready, 'music'));
        await fs.writeFile(path.join(ready, 'music', 'track06.ogg'), track);
        report.release = provenance.release;
        report.sourceMap = provenance.sourceMap;
        await fs.copyFile(path.join(src, 'sources.json'), path.join(ready, 'sources.json'));
    }
    const monsterDir = path.join(ready, 'monsters');
    await fs.mkdir(monsterDir);
    for (const name of ['soldier', 'dog', 'ogre', 'shambler']) {
        const file = name + '.wiscene';
        const counts = await importScene(name, path.join(monsters, name + '.glb'), path.join(monsterDir, file));
        report.assets.push({ file: 'monsters/' + file, source: 'LibreQuake/' + name, counts });
    }
    for (const notice of ['COPYING', 'CREDITS'])
        await fs.copyFile(path.join(monsters, notice), path.join(monsterDir, notice));
    await fs.writeFile(path.join(ready, 'catalog.json'), JSON.stringify(report, null, 2) + '\n');
    try {
        await fs.rename(destination, backup);
        movedOld = true;
    } catch (e) {
        if (e.code !== 'ENOENT') throw e;
    }
    try {
        await fs.rename(ready, destination);
    } catch (e) {
        if (movedOld) {
            await fs.rename(backup, destination);
            movedOld = false;
        }
        throw e;
    }
    movedOld = false;
    console.log('Published', report.assets.length, 'Wicked scenes to', destination);
} finally {
    if (!movedOld) await fs.rm(stage, { recursive: true, force: true });
}

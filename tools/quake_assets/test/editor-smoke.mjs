import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { run } from '../quake-assets.mjs';
import { tinyPak } from './fixtures.mjs';

if (!process.argv[2]) throw new Error('Usage: node editor-smoke.mjs <path-to-Editor.exe>');
const editor = path.resolve(process.argv[2]);
const scratch = await fs.mkdtemp(path.join(os.tmpdir(), 'ltech quake editor '));
try {
    const pak = path.join(scratch, 'fixture.pak');
    const assets = path.join(scratch, 'assets');
    await fs.writeFile(pak, tinyPak());
    await run(['convert', pak, assets]);
    for (const [asset, expected, entities] of [
        ['maps/floor.bsp', [1, 0, 0, 0], 2],
        ['progs/bot.mdl', [1, 2, 2, 2], 0],
    ]) {
        const source = path.join(assets, asset + '.glb');
        const scene = path.join(scratch, path.basename(asset) + '.wiscene');
        const result = spawnSync(editor, ['--import-quake-glb', source, scene], {
            cwd: scratch,
            encoding: 'utf8',
            timeout: 120000,
            windowsHide: true,
        });
        if (result.error) throw result.error;
        assert.equal(result.status, 0, result.stderr || result.stdout);
        const numbers =
            /meshes=(\d+) animations=(\d+) morphTargets=(\d+) texturedMaterials=(\d+) sampledClips=(\d+) mapEntities=(\d+)/.exec(
                result.stdout,
            );
        assert(numbers, 'Editor did not report reloaded resource counts');
        const [, meshes, clips, morphs, textured, sampled, mapEntities] = [...numbers].map(Number);
        assert.deepEqual([meshes, clips, morphs, sampled], expected);
        assert.equal(mapEntities, entities);
        assert(textured >= 1);
        assert((await fs.stat(scene)).size > 0);
        console.log(asset, numbers[0]);
    }
} finally {
    await fs.rm(scratch, { recursive: true, force: true });
}

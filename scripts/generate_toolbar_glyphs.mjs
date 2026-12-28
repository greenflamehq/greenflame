// Optional asset maintenance only: node scripts/generate_toolbar_glyphs.mjs [--check]
// Requires Node.js and ImageMagick 7 with its librsvg delegate; neither is needed to
// build the app. Renders resources/<name>.svg to the embedded resources/<name>-mask.png.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { copyFileSync, mkdtempSync, readFileSync, readdirSync, rmdirSync, unlinkSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../', import.meta.url));
// Masks are drawn 1:1: kToolbarButtonSizePx (36, overlay_window.cpp) minus
// 2 x kButtonGlyphInsetD2D (8, overlay_button.cpp). The overlay draws in physical
// pixels at every DPI, so one size serves every scale.
const glyphPx = 20;
const names = ['brush', 'highlighter', 'line_arrow', 'line', 'arrow', 'line_start', 'line_both',
    'rectangle', 'filled_rectangle', 'ellipse', 'filled_ellipse', 'obfuscate', 'text', 'bubble',
    'cursor', 'pin', 'help'];
assert.ok(process.argv.slice(2).every(arg => arg === '--check'), 'Only --check is supported');
const checkOnly = process.argv.includes('--check');
const magick = (...args) => execFileSync('magick', args, { cwd: root, maxBuffer: 16 * 1024 * 1024 });
// Pin librsvg: ImageMagick's own MSVG renders different coverage. No fallback.
const render = (name, out) => magick('-background', 'none', '-density', '96',
    'RSVG:resources/' + name + '.svg', '-channel', 'RGB', '-evaluate', 'set', '100%', '+channel',
    '-colorspace', 'Gray', '-depth', '8', '-strip', '-define', 'png:color-type=4', out);
const temp = mkdtempSync(join(tmpdir(), 'greenflame-glyphs-'));
try {
    for (const name of names) {
        const fresh = join(temp, name + '.png');
        const target = 'resources/' + name + '-mask.png';
        render(name, fresh);
        if (!checkOnly) copyFileSync(fresh, join(root, target));
        const png = readFileSync(join(root, target));
        assert.equal(png.readUInt32BE(16), glyphPx, target + ' width');
        assert.equal(png.readUInt32BE(20), glyphPx, target + ' height');
        assert.equal(png[24], 8, target + ' must be 8-bit');
        assert.equal(png[25], 4, target + ' must be gray+alpha (PNG colour type 4)');
        const alpha = magick(target, '-alpha', 'extract', '-depth', '8', 'gray:-');
        assert.deepEqual(alpha, magick(fresh, '-alpha', 'extract', '-depth', '8', 'gray:-'),
            target + ' must match the librsvg render of resources/' + name + '.svg');
        assert.ok(alpha.some(value => value > 0), target + ' must not be blank');
        const gray = magick(target, '-alpha', 'off', '-depth', '8', 'gray:-');
        assert.ok(gray.every(value => value === 255), target + ' must be white (alpha-only)');
    }
    console.log('Verified ' + names.length + ' toolbar glyph masks at ' + glyphPx + ' px against their SVG sources.');
} finally {
    for (const file of readdirSync(temp)) unlinkSync(join(temp, file));
    rmdirSync(temp);
}

// Optional presentation renders. No filtering is applied to the sprite cells.
import { execFileSync } from 'node:child_process'
import { mkdtempSync, writeFileSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { xy } from './shape.mjs'
import { anchor } from './swing.mjs'

const ff = (args, input) =>
    execFileSync('ffmpeg', ['-y', '-loglevel', 'error', ...args], { input, maxBuffer: 16000000 })
const gold = '#f4bf72',
    ivory = '#f4ecd8',
    sage = '#a9c5be',
    line = '#536665'
function label(x, y, s, txt, color = sage, align = 'start', font = 'DejaVu Sans Mono', tracking = 1) {
    return `<text x="${x}" y="${y}" font-family="${font}" font-size="${s}" fill="${color}" text-anchor="${align}" letter-spacing="${tracking}">${txt}</text>`
}
const rect = (x, y, w, h, color) => `<rect x="${x}" y="${y}" width="${w}" height="${h}" fill="${color}"/>`
const diamond = (x, y, c) => `<path d="M${x},${y - 6} l6,6 -6,6 -6,-6Z" fill="${c}"/>`
function surface(w, h, svg) {
    const src = `<svg xmlns="http://www.w3.org/2000/svg" width="${w}" height="${h}">
        ${rect(0, 0, w, h, '#142025')}${svg}</svg>`
    const input = execFileSync('rsvg-convert', [], { input: src })
    return ff(['-i', 'pipe:0', '-f', 'rawvideo', '-pix_fmt', 'rgb24', 'pipe:1'], input)
}
function save(rgb, w, h, path) {
    ff(
        ['-f', 'rawvideo', '-s', w + 'x' + h, '-pix_fmt', 'rgb24', '-i', 'pipe:0', '-frames:v', '1', path],
        rgb,
    )
}
function draw(frame, palette, buf, width, ox, oy, scale) {
    for (const [k, c] of frame) {
        const [x, y] = xy(k)
        for (let i = 0; i < scale; i++) {
            const start = 3 * ((oy + (anchor + y) * scale + i) * width + ox + (anchor + x) * scale)
            buf.fill(palette.subarray(c * 3, c * 3 + 3), start, start + 3 * scale)
        }
    }
}

function sheet(rows, palette, info) {
    const w = 1544,
        h = 1292
    let s = label(54, 48, 17, 'BRITANNIA RELIT    /    SHAPE 501', gold, 'start', undefined, 2)
    s += label(50, 108, 52, 'Cyclops', ivory, 'start', 'DejaVu Serif', 0)
    s += label(306, 104, 23, 'Two-handed strike', sage, 'start', 'DejaVu Sans', 0)
    s += diamond(1013, 91, gold) + label(1032, 97, 17, 'NEW POSE', gold)
    s += diamond(1170, 91, sage) + label(1189, 97, 17, 'SOURCE', sage)
    s += label(1490, 97, 17, '3× PIXELS', ivory, 'end')
    const cells = []
    for (let view = 0; view < 2; view++) {
        const top = 151 + view * 556
        s += label(54, top + 15, 17, view ? 'NORTH' : 'SOUTH', ivory, 'start', undefined, 3)
        s += rect(152, top + 8, 1338, 1, line)
        for (let i = 0; i < 12; i++) {
            const x = 52 + (i % 6) * 240,
                y = top + 35 + Math.floor(i / 6) * 247
            const source = info.sourceColumns.includes(i)
            const c = source ? sage : gold
            s += rect(x, y, 238, 245, i === 8 ? '#44423b' : '#293a40')
            s += diamond(x + 24, y + 22, c) + label(x + 39, y + 28, 16, String(i + 1).padStart(2, '0'), c)
            const name = { 0: 'GUARD', 3: 'LOAD', 4: 'SWING', 8: 'CONTACT', 9: 'RETURN' }[i]
            if (name) s += label(x + 222, y + 28, 15, name, ivory, 'end')
            cells.push([rows[view][i], x - 1, y + (view ? 20 : 6)])
        }
    }
    const buf = surface(w, h, s)
    for (const [frame, x, y] of cells) draw(frame, palette, buf, w, x, y, 3)
    save(buf, w, h, 'out/cyclops-sheet.png')
}

function comparison(rows, palette, info) {
    const w = 736,
        h = 734,
        dir = mkdtempSync(join(tmpdir(), 'exult-501-'))
    try {
        let s =
            label(184, 43, 21, 'ORIGINAL', sage, 'middle', undefined, 3) +
            label(552, 43, 21, 'IN-BETWEENS', gold, 'middle', undefined, 3)
        for (let col = 0; col < 2; col++)
            for (let row = 0; row < 2; row++) {
                s += rect(14 + 355 * col, 66 + 311 * row, 353, 309, '#293a40')
            }
        s +=
            label(24, 716, 15, 'CYCLOPS    /    501', sage) +
            label(712, 716, 15, '03   →   12  POSES', gold, 'end')
        const base = surface(w, h, s)
        const times = info.durationMs
        const starts = times.map((_, i) => times.slice(0, i).reduce((a, b) => a + b, 0))
        const ticks = [...new Set([...starts, 200, 600])].sort((a, b) => a - b)
        for (const [i, t] of ticks.entries()) {
            const buf = Buffer.from(base)
            const before = info.originalColumns[Math.floor(t / 200) % 3]
            const after = t === 600 ? 0 : starts.findLastIndex((ms) => ms <= t)
            for (let r = 0; r < 2; r++) {
                const y = 50 + 311 * r + (r ? 28 : 0)
                draw(rows[r][before], palette, buf, w, 30, y, 4)
                draw(rows[r][after], palette, buf, w, 385, y, 4)
            }
            save(buf, w, h, join(dir, i + '.png'))
        }
        for (const speed of [1, 2]) {
            const list = ticks
                .map(
                    (t, i) =>
                        `file '${i}.png'\noption framerate 100\nduration ${(speed * ((ticks[i + 1] ?? 1100) - t)) / 1000}\n`,
                )
                .join('')
            writeFileSync(join(dir, 'frames.txt'), list)
            ff([
                '-f',
                'concat',
                '-safe',
                '0',
                '-i',
                join(dir, 'frames.txt'),
                '-filter_complex',
                'split[a][b];[a]palettegen=reserve_transparent=0[p];[b][p]paletteuse=dither=none',
                '-fps_mode',
                'passthrough',
                '-final_delay',
                String(speed * 50),
                '-loop',
                '0',
                resolve('out/cyclops-' + (speed === 1 ? 'comparison' : 'slow') + '.gif'),
            ])
        }
    } finally {
        rmSync(dir, { recursive: true, force: true })
    }
}
export function preview(rows, palette, manifest) {
    sheet(rows, palette, manifest)
    comparison(rows, palette, manifest)
}

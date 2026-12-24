import { mkdirSync, writeFileSync } from 'node:fs'
import assert from 'node:assert/strict'
import { load, png, xy, encode, decode } from './shape.mjs'
import { swing, transpose, size, anchor } from './swing.mjs'

const dir = process.argv[2]
if (!dir) throw Error('Pass the STATIC directory as the first argument')
const { frames, palette } = load(dir)
const south = swing(frames, false),
    north = swing(frames, true)
const rows = [south, north, south.map(transpose), north.map(transpose)]
const timing = [50, 50, 60, 80, 50, 40, 40, 30, 80, 40, 40, 40]
const sum = (a) => a.reduce((x, y) => x + y, 0)
assert.equal(sum(timing.slice(0, 8)), 400)
assert.equal(sum(timing), 600)
const width = timing.length * size
const pixels = Buffer.alloc(width * rows.length * size, 255)
const colors = new Set(frames.flatMap((f) => [...f.values()]))

function verify(frame) {
    // All parts must belong to one eight-connected silhouette.
    const left = new Set(frame.keys()),
        stack = [left.values().next().value]
    while (stack.length) {
        const k = stack.pop()
        if (!left.delete(k)) continue
        for (const d of [-257, -256, -255, -1, 1, 255, 256, 257]) if (left.has(k + d)) stack.push(k + d)
    }
    assert.equal(left.size, 0, 'Detached pixels')
    assert.deepEqual(transpose(transpose(frame)), frame)
}

for (const [r, row] of rows.entries()) {
    assert.equal(row.length, timing.length)
    const seen = new Set()
    for (const [n, f] of row.entries()) {
        verify(f)
        for (const [k, c] of f) {
            const [dx, dy] = xy(k),
                x = anchor + dx,
                y = anchor + dy
            assert(colors.has(c) && c !== 255)
            assert(x > 0 && x < size - 1 && y > 0 && y < size - 1, 'Clipped frame')
            pixels[(r * size + y) * width + n * size + x] = c
        }
        seen.add(JSON.stringify([...f].sort(([a], [b]) => a - b)))
    }
    assert.equal(seen.size, row.length, 'Duplicate poses')
}

mkdirSync('out', { recursive: true })
png('out/cyclops.png', pixels, width, palette)
const native = [...south, ...north]
const shape = encode(native)
assert.deepEqual(decode(shape), native)
writeFileSync('out/cyclops-attack.shp', shape)
const manifest = {
    cell: [size, size],
    hotspot: [anchor, anchor],
    rows: ['south', 'north', 'east', 'west'],
    durationMs: timing,
    originalColumns: [0, 2, 8],
    sourceColumns: [0, 1, 2, 8],
    contactColumn: 8,
}
writeFileSync('out/cyclops.json', JSON.stringify(manifest, null, 2) + '\n')
console.log('Verified 48 distinct cells within their rows, all connected and inside the margins.')
if (process.argv.includes('--preview')) {
    const { preview } = await import('./preview.mjs')
    preview(rows, palette, manifest)
}

import { readFileSync, writeFileSync } from 'node:fs'
import { deflateSync } from 'node:zlib'
import { join } from 'node:path'

function entry(file, n) {
    const bytes = readFileSync(file)
    const start = bytes.readUInt32LE(128 + n * 8)
    return bytes.subarray(start, start + bytes.readUInt32LE(132 + n * 8))
}

// Keep the engine's signed coordinates relative to the hotspot.
export function load(dir) {
    const data = entry(join(dir, 'SHAPES.VGA'), 501)
    const rgb = entry(join(dir, 'PALETTES.FLX'), 0)
    const palette = Buffer.from(rgb.subarray(0, 768).map((c) => Math.round((c * 255) / 63)))
    return { frames: decode(data), palette }
}

export function decode(data) {
    if (data.length !== data.readUInt32LE(0)) throw Error('Expected a full RLE shape')
    const frames = []
    for (let offset = 4; offset < data.readUInt32LE(4); offset += 4) {
        let p = data.readUInt32LE(offset) + 8
        const frame = new Map()
        frames.push(frame)
        const word = () => {
            p += 2
            return data.readInt16LE(p - 2)
        }
        for (let line; (line = word()) !== 0; ) {
            let x = word(),
                y = word(),
                left = line >> 1
            while (left > 0) {
                const run = line & 1 ? data[p++] : left * 2
                if (!(run >> 1) || run >> 1 > left) throw Error('Bad span')
                left -= run >> 1
                for (let i = 0; i < run >> 1; i++) frame.set(x++ + y * 256, data[run & 1 ? p : p++])
                if (run & 1) p++
            }
        }
    }
    return frames
}

function be(value) {
    const b = Buffer.alloc(4)
    b.writeUInt32BE(value >>> 0)
    return b
}
function chunk(type, data) {
    const bytes = Buffer.concat([Buffer.from(type), data])
    let crc = -1
    for (const byte of bytes) {
        crc ^= byte
        for (let i = 0; i < 8; i++) crc = (crc >>> 1) ^ (crc & 1 ? 0xedb88320 : 0)
    }
    return Buffer.concat([be(data.length), bytes, be(~crc)])
}
export function png(file, pixels, width, palette) {
    const height = pixels.length / width,
        data = Buffer.alloc((width + 1) * height)
    for (let i = 0; i < height; i++) pixels.copy(data, 1 + i * (width + 1), i * width, (i + 1) * width)
    const alpha = Buffer.alloc(256, 255)
    alpha[255] = 0
    writeFileSync(
        file,
        Buffer.concat([
            Buffer.from('89504e470d0a1a0a', 'hex'),
            chunk('IHDR', Buffer.concat([be(width), be(height), Buffer.from([8, 3, 0, 0, 0])])),
            chunk('PLTE', palette),
            chunk('tRNS', alpha),
            chunk('IDAT', deflateSync(data)),
            chunk('IEND', Buffer.alloc(0)),
        ]),
    )
}
export function xy(key) {
    const y = Math.round(key / 256)
    return [key - y * 256, y]
}

// Standalone animation for Exult Studio. Use literal scanlines and include
// the hotspot inside the extents even on frames that end before it.
export function encode(frames) {
    const header = Buffer.alloc(4 * (frames.length + 1))
    const out = [header]
    let offset = header.length
    for (const [i, f] of frames.entries()) {
        header.writeUInt32LE(offset, 4 * (i + 1))
        const keys = [...f.keys()].sort((a, b) => a - b)
        const xs = keys.map((k) => xy(k)[0]),
            ys = keys.map((k) => xy(k)[1])
        const bytes = []
        function word(n) {
            bytes.push(n & 255, (n >> 8) & 255)
        }
        word(Math.max(0, ...xs))
        word(-Math.min(0, ...xs))
        word(-Math.min(0, ...ys))
        word(Math.max(0, ...ys))
        for (let j = 0; j < keys.length; ) {
            const start = j++
            while (j < keys.length && keys[j] === keys[j - 1] + 1) j++
            word(2 * (j - start))
            word(xs[start])
            word(ys[start])
            for (let k = start; k < j; k++) bytes.push(f.get(keys[k]))
        }
        word(0)
        out.push(Buffer.from(bytes))
        offset += bytes.length
    }
    header.writeUInt32LE(offset)
    return Buffer.concat(out)
}

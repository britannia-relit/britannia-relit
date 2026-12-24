// Exult shape 501, 80 pixel drawing field with the actor hotspot at (68,68).
import { xy } from './shape.mjs'
export const size = 80,
    anchor = 68
const key = (x, y) => (y - anchor) * 256 + x - anchor
const clamp = (x, a, b) => Math.max(a, Math.min(x, b))
const { hypot, round } = Math

function stamp(dst, src, keep, dx = 0, dy = 0) {
    for (const [k, c] of src) {
        const [u, v] = xy(k)
        if (keep(u + anchor, v + anchor)) dst.set(k + dx + 256 * dy, c)
    }
}
function outline(f) {
    for (const [k, c] of [...f]) {
        if (!c || c >= 189) continue
        for (const d of [-256, 256, -1, 1]) if (!f.has(k + d)) f.set(k + d, 0)
    }
}

// Cross sections run from the shadow side of each muscle to the lit side.
// Longitudinal bands separate the deltoid, biceps, elbow and forearm.
// prettier-ignore
const bicep=[
    'ba987654568','aa866544458','a8654333357','97543222346',
    '97543212346','98654322457','a9865443468','ba987655678','bba99877889'
]
// prettier-ignore
const forearm=[
    '99987767889','98655445567','97544332357','96543221357',
    '97543222357','98543324567','86432345678','76543456778','76544556678'
]
function muscle(dst, a, b, width, ramp, dark = 0) {
    const [x0, y0] = a,
        [x1, y1] = b,
        dx = x1 - x0,
        dy = y1 - y0
    const len = hypot(dx, dy)
    const light = dy + dx * 0.6 > 0 ? 1 : -1
    for (let y = Math.min(y0, y1) - 6; y <= Math.max(y0, y1) + 6; y++) {
        for (let x = Math.min(x0, x1) - 6; x <= Math.max(x0, x1) + 6; x++) {
            const along = ((x - x0) * dx + (y - y0) * dy) / len
            const across = ((x - x0) * -dy + (y - y0) * dx) / len
            const t = clamp(along / len, 0, 1)
            const radius =
                width *
                (ramp === bicep
                    ? 0.74 + 0.26 * Math.sin(t * Math.PI)
                    : 0.78 + 0.21 * Math.sin((t + 0.06) * Math.PI * 1.35))
            if (hypot(across, along - len * t) > radius) continue
            const row = round(8 * t)
            const col = round(clamp(5 + (5 * light * across) / radius, 0, 10))
            const groove = ramp === forearm && col === 4 && row > 2 && row < 7 ? 1 : 0
            const rim = (col === 10 || col === 0) && row > 1 && row < 6 ? 1 : 0
            // A narrow crease under the biceps keeps the elbow readable.
            const crease = ramp === forearm && row === 0 && col < 6 && along >= 0 ? 2 : 0
            const level = parseInt(ramp[row][col], 16) + dark + groove + rim + crease
            dst.set(key(x, y), 178 + Math.min(13, level))
        }
    }
}

// Pixel clusters for fingers at three stages of the turn, in the skin ramp.
// prettier-ignore
const open=[
    ' 832337 ', ' a4234##','  436234','  428624',' 436b#64',' 846b#  ',
    ' #2b6d# ', ' #3#86# ', '  # #8  ', '     #  '
]
// prettier-ignore
const turn=[
    ' 832337 ', ' a42348#','  436234','  328624','  36b#64','  46b# #',
    '  2b6d# ', '  3#86# ', '  # #8  ', '     #  '
]
// prettier-ignore
const cupped=[
    ' 75446  ',' 832337 ',' a22348#','  1634##','  1c24c ',
    '  4864c ','   4c8# ','   #238 ','    #38 ','     ## '
]
// prettier-ignore
const up=[
    ' #5# cc  ',' 785#c5# ',' 6785684#',' 8632344#','  8843236',
    '  #884454','   ##8324','     8574'
]
// prettier-ignore
const rising=[
    '    #5# ','   #67a#','  #6348#',' #53249#',' #4336a#',
    ' #8446b#',' #8546# ','  #54#  '
]
// prettier-ignore
const edge=[
    '     ##','    #46','   #536','  #632a','  #62ac',' #6396c',
    ' #4363c',' #4336b',' #9446#','  #96# '
]
function hand(dst, at, art, cx, cy, flip) {
    art.forEach((s, y) =>
        [...s].forEach((ch, x) => {
            if (ch === ' ') return
            const k = key(at[0] + (x - cx) * (flip ? -1 : 1), at[1] + y - cy)
            if (ch !== '#') dst.set(k, 178 + parseInt(ch, 16))
            else if (!dst.has(k)) dst.set(k, 0)
        }),
    )
}

// Elbows and wrists are keyed independently. The body leads on the way in,
// the elbows lead on release. The last three drawings take a shorter path home.
//  lift     far elbow/wrist   near elbow/wrist   hand profile
// prettier-ignore
const front=[
    [-1, [12,38],[10,45], [62,39],[67,45], open],
    [ 0, [13,40],[14,49], [62,40],[63,49], open],
    [ 0, [15,42],[18,52], [60,42],[58,52], turn],
    [ 1, [19,44],[23,54], [56,44],[51,54], cupped],
    [ 2, [23,45],[29,55], [50,45],[44,55], cupped],
    [ 2, [23,44],[30,54], [49,44],[43,54], cupped],
    [ 1, [20,42],[23,50], [54,42],[50,50], cupped],
    [ 0, [18,40],[20,46], [56,40],[55,46], open],
]
function south(frames, [lift, el, wl, er, wr, art]) {
    const f = new Map(),
        part = frames[21]
    muscle(f, [19, 33 + lift], el, 4.4, bicep, 2)

    muscle(f, el, wl, 3.8, forearm, 1)
    hand(f, wl, art, 3, 1, false)
    outline(f)
    // Keep both feet planted, even as the ribcage moves against the belt.
    stamp(f, part, (x, y) => y >= 41 && x >= 35 && (y >= 56 || x <= 59) && (y > 42 || x <= 55))
    // Cap the thigh where the old wrist occluded it and close the belt.
    for (const [x, y, t] of [
        [56, 42, '###'],
        [58, 43, '7#'],
        [60, 44, '#'],
        [60, 45, 'd'],
        [60, 46, 'd'],
        [60, 47, 'a'],
        [60, 48, 'a'],
        [60, 49, 'b'],
        [60, 50, 'c'],
        [60, 51, 'd'],
        [48, 40, 'b99a###'],
        [48, 41, '#X#'],
    ]) {
        for (const [i, c] of [...t].entries())
            if (!f.has(key(x + i, y))) {
                f.set(key(x + i, y), c === '#' ? 0 : c === 'X' ? 115 : 178 + parseInt(c, 16))
            }
    }
    // Use the exposed outside contour of the guard, with the attack face.
    stamp(
        f,
        frames[19],
        (x, y) =>
            y <= 32 || (x >= 30 && x <= 55 && y <= 36) || (x >= 54 && x <= 57 && y <= 34 && er[0] <= 56),
        0,
        lift,
    )
    stamp(
        f,
        part,
        (x, y) =>
            y >= 25 &&
            y <= 44 &&
            x >= 16 &&
            x <= 53 &&
            (x >= 19 || y <= 33) &&
            (y < 34 || x >= 20) &&
            (y < 38 || x >= 23) &&
            (y < 41 || x <= 49),
        0,
        lift,
    )
    for (const [x, y] of [
        [24, 40],
        [25, 41],
        [26, 41],
        [28, 42],
        [29, 42],
        [30, 42],
        [31, 43],
        [54, 33],
        [55, 34],
        [55, 35],
        [55, 36],
        [55, 37],
    ]) {
        const k = key(x, y + lift)
        if (!f.has(k)) f.set(k, 0)
    }
    const near = new Map()
    muscle(near, [52, 34 + lift], er, 4.3, bicep)
    muscle(near, er, wr, 3.9, forearm)
    hand(near, wr, art, 3, 1, true)
    outline(near)
    stamp(f, near, () => true)
    stamp(
        f,
        part,
        (x, y) => x >= 45 && x <= 55 && y >= 28 && y <= 37 && hypot(x - 51, y - 32) <= 5.3,
        0,
        lift,
    )
    return f
}

// prettier-ignore
const rear=[
    [ 1, [15,40],[13,33], [59,36],[67,32], up],
    [ 0, [13,36],[10,27], [60,33],[67,26], up],
    [ 0, [12,31],[11,20], [60,29],[63,19], rising],
    [-1, [14,29],[15,16], [57,26],[57,15], edge],
    [-1, [17,26],[23,14], [52,22],[44,13], edge],
    [-1, [18,28],[23,17], [50,24],[44,16], edge],
    [ 0, [16,34],[15,24], [55,30],[54,21], rising],
    [ 0, [18,40],[19,33], [58,34],[61,29], up],
]
function north(frames, [lift, el, wl, er, wr, art]) {
    const f = new Map(),
        part = frames[5]
    muscle(f, [19, 34 + lift], el, 4.1, bicep, 2)
    muscle(f, el, wl, 3.8, forearm, 1)
    muscle(f, [49, 31 + lift], er, 4.1, bicep)
    muscle(f, er, wr, 3.5, forearm)
    for (const [w, flip] of [
        [wl, false],
        [wr, true],
    ]) {
        if (art === up) hand(f, w, up, 6, 6, flip)
        else if (art === rising) hand(f, w, rising, 3, 6, flip)
        else hand(f, w, edge, 2, 8, flip)
    }
    outline(f)
    stamp(f, part, (x, y) => y >= 43 && x >= 33)
    const left = [19, 18, 16, 15, 14, 14, 14, 14, 14, 14, 15, 17, 19, 21, 24, 27, 32, 35]
    const right = [53, 54, 54, 54, 54, 53, 52, 51, 50, 50, 51, 52, 54, 54, 53, 51, 49, 47]
    stamp(
        f,
        part,
        (x, y) =>
            (y < 29 && x >= 19 && x <= 53) || (y >= 29 && y <= 46 && x >= left[y - 29] && x <= right[y - 29]),
        0,
        lift,
    )
    if (er[1] <= 24) {
        stamp(f, frames[6], (x, y) => x >= 43 && y >= 25 && y <= 38 && (x <= 49 || y < 35))
        for (let y = 31; y < 36; y++)
            for (let x = 52; x <= 54; x++) {
                if (!frames[6].has(key(x, y)) && !f.has(key(x, y - 1))) f.delete(key(x, y))
            }
    }
    // Taper the edges of the shoulder when the elbow swings above it.
    for (const [x, y] of [
        [15, 39],
        [16, 40],
        [18, 41],
        [20, 42],
        [22, 43],
        [23, 43],
        [25, 44],
        [26, 44],
        [27, 44],
        [28, 45],
        [29, 45],
        [30, 45],
        [31, 45],
        [51, 37],
        [51, 38],
        [52, 39],
        [53, 40],
    ]) {
        const k = key(x, y + lift)
        if (!f.has(k)) f.set(k, 0)
    }
    if (lift > 0) f.set(key(52, 39), 190)
    return f
}

export function swing(frames, back) {
    const i = back ? 3 : 19
    const poses = (back ? rear : front).map((pose) => (back ? north : south)(frames, pose))
    return [frames[i], frames[i + 1], frames[i + 2], ...poses.slice(0, 5), frames[i + 3], ...poses.slice(5)]
}

export function transpose(frame) {
    return new Map(
        [...frame].map(([k, c]) => {
            const [x, y] = xy(k)
            return [y + x * 256, c]
        }),
    )
}

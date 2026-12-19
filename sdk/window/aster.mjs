// SPDX-License-Identifier: GPL-2.0-only
// Guest QuickJS module. The file descriptor belongs to the preview job.
export const WIDTH = 480, HEIGHT = 272
export const IDLE = 0, KEY = 1, CLICK = 2
export const SMALL = 0, BODY = 1, BOLD = 2, LABEL = 3, HEADING = 4, TITLE = 5, MONO = 6, CODE = 7

function transfer(op, fd, buf, length) {
    for (let offset = 0; offset < length; ) {
        const n = op(fd, buf, offset, length - offset)
        if (n <= 0) throw new Error('Aster device transfer failed (' + n + ')')
        offset += n
    }
}
let atlas, view
function glyph(font, c) {
    if (!atlas) {
        const f = std.open('/lib/aster-fonts.bin', 'rb')
        if (!f) throw new Error('Missing Aster fonts')
        try {
            f.seek(0, std.SEEK_END)
            const length = f.tell()
            f.seek(0, std.SEEK_SET)
            atlas = new Uint8Array(length)
            if (f.read(atlas.buffer, 0, length) !== length) throw new Error('Cannot read fonts')
            view = new DataView(atlas.buffer)
        } finally { f.close() }
    }
    return ((font & 7) * 95 + (c >= 32 && c <= 126 ? c : 63) - 32) * 8
}
export function measure(value, font = BODY) {
    let width = 0
    const s = String(value)
    for (let i = 0; i < s.length; i++) {
        const g = glyph(font, s.charCodeAt(i))
        width += atlas[view.getUint32(g, true)]
    }
    return width
}
function mix(a, b, t) {
    if (t === 255) return b
    const u = 256 - t
    return ((((a & 0xff00ff) * u + (b & 0xff00ff) * t) & 0xff00ff00) >>> 8) |
           ((((a & 0xff00) * u + (b & 0xff00) * t) & 0xff0000) >>> 8)
}
export class Canvas {
    constructor() {
        this.width = WIDTH
        this.height = HEIGHT
        this.pixels = new Uint32Array(WIDTH * HEIGHT)
        this.event = new Int32Array(5)
        this.fd = os.open('/dev/aster', os.O_RDWR)
        if (this.fd < 0) throw new Error('Open this program with preview or Ctrl+Shift+R')
    }
    clear(color = 0xffffff) {
        this.pixels.fill(color & 0xffffff)
    }
    rect(x, y, w, h, color, radius = 0) {
        x |= 0; y |= 0; w |= 0; h |= 0
        const r = Math.max(0, Math.min(radius | 0, w >> 1, h >> 1))
        const start = Math.max(y, 0), end = Math.min(y + h, HEIGHT)
        if (w < 1 || h < 1 || x >= WIDTH || x + w <= 0) return
        for (let j = start; j < end; j++) {
            const d = Math.max(0, r - (j - y + 0.5), r - (y + h - j - 0.5))
            const cut = d ? r - Math.round(Math.sqrt(r * r - d * d)) : 0
            const a = Math.max(x + cut, 0), b = Math.min(x + w - cut, WIDTH)
            if (b > a) this.pixels.fill(color & 0xffffff, j * WIDTH + a, j * WIDTH + b)
        }
    }
    circle(x, y, radius, color) {
        radius |= 0; x |= 0; y |= 0
        for (let j = Math.max(0, y - radius); j <= Math.min(HEIGHT - 1, y + radius); j++) {
            const dx = Math.floor(Math.sqrt(radius ** 2 - (y - j) ** 2))
            this.rect(x - dx, j, 2 * dx + 1, 1, color)
        }
    }
    text(x, y, value, color = 0x12213a, font = BODY, maxWidth = WIDTH) {
        const s = String(value), right = Math.min(WIDTH, x + maxWidth)
        x |= 0; y |= 0
        for (let i = 0; i < s.length && x < right; i++) {
            const g = glyph(font, s.charCodeAt(i))
            const data = view.getUint32(g, true)
            const gx = x + view.getInt8(g + 4), gy = y + view.getInt8(g + 5)
            const w = atlas[g + 6], h = atlas[g + 7]
            for (let j = Math.max(0, -gy); j < h && gy + j < HEIGHT; j++) {
                let p = (gy + j) * WIDTH + gx
                for (let k = Math.max(0, -gx); k < w && gx + k < right; k++) {
                    const bit = j * w + k, byte = atlas[data + 1 + (bit >> 1)]
                    const a = bit & 1 ? byte & 15 : byte >> 4
                    if (a) this.pixels[p + k] = mix(this.pixels[p + k], color, a * 17)
                }
            }
            x += atlas[data]
        }
        return x
    }
    present() {
        transfer(os.write, this.fd, this.pixels.buffer, this.pixels.byteLength)
    }
    nextEvent() {
        transfer(os.read, this.fd, this.event.buffer, 20)
        const [type, key, modifiers, x, y] = this.event
        return {type, key, modifiers, x, y}
    }
    // Let the QuickJS event loop sleep in poll(2) between events.
    listen(callback) {
        os.setReadHandler(this.fd, callback ? () => callback(this.nextEvent()) : null)
    }
    close() {
        if (this.fd < 0) return
        this.listen(null)
        os.close(this.fd)
        this.fd = -1
    }
}

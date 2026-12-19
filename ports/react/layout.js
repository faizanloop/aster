// SPDX-License-Identifier: GPL-2.0-only
// A compact layout engine for Aster's fixed-size pixel surface. It implements
// documented host components and a small style vocabulary, not a browser DOM.
import {measure, SMALL, BODY, BOLD, LABEL, HEADING, TITLE, MONO,
        WIDTH, HEIGHT} from '../../sdk/window/aster.mjs'

const ink = 0x12213a, muted = 0x536885, accent = 0x215edc
const colors = {
    black:0, white:0xffffff, blue:0x245eea, red:0xd52f4a, green:0x148151, purple:0x754cba,
    navy:0x102749, teal:0x0b817c, orange:0xff8540, yellow:0xffde62, pink:0xf397b6,
    gray:0x666666, grey:0x666666, transparent:null
}
const lineHeight = [17,20,20,22,28,40,20,17]
const defaults = {
    h1:TITLE, h2:HEADING, h3:LABEL, h4:BOLD, small:SMALL, code:MONO, pre:MONO,
    b:BOLD, strong:BOLD, button:BOLD, output:HEADING, input:BODY, textarea:BODY
}
const inline = new Set(['#text','br','em','i','b','strong','small','span','label','code'])
const limit = (n, max) => Math.min(max, Math.max(0, n))
export function color(value, fallback) {
    if (value == null) return fallback
    if (typeof value === 'number') return value & 0xffffff
    const name = String(value).toLowerCase().trim()
    if (/^#[0-9a-f]{6}$/.test(name)) return parseInt(name.slice(1), 16)
    if (/^#[0-9a-f]{3}$/.test(name)) return parseInt(name.slice(1).split('').map(c=>c+c).join(''), 16)
    const rgb = name.match(/^rgb\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)$/)
    if (rgb) return limit(+rgb[1],255)*65536 + limit(+rgb[2],255)*256 + limit(+rgb[3],255)
    return Object.hasOwn(colors, name) ? colors[name] : fallback
}
function px(value, fallback, parent = 0) {
    const n = parseFloat(value)
    if (!Number.isFinite(n)) return fallback
    return limit(Math.round(String(value).endsWith('%') ? n * parent / 100 : n), 16384)
}
function chooseFont(style, base) {
    const n = px(style.fontSize, 0)
    if (n >= 32) return TITLE
    if (n >= 20) return HEADING
    if (n >= 16) return LABEL
    if (style.fontWeight === 'bold' || +style.fontWeight >= 600) return BOLD
    if (String(style.fontFamily).includes('mono')) return MONO
    if (n) return n < 14 ? SMALL : BODY
    return base
}
const visible = node => !node.hidden && !node.props.hidden && node.props.style?.display !== 'none'
function flatten(node) {
    if (!visible(node)) return ''
    if (node.type === 'br') return '\n'
    if (node.type === '#text') return node.value
    return node.children.map(flatten).join('')
}
function wrap(text, font, width) {
    const lines = []
    for (let segment of text.split('\n')) {
        if (!segment) { lines.push(''); continue }
        while (segment) {
            let fit = 0, last = 0, k = 0
            for (; k < segment.length; k++) {
                const c = segment[k]
                fit += measure(c, font)
                if (k && fit > width) break
                if (c === ' ') last = k + 1
            }
            if (k < segment.length && last) k = last
            lines.push(segment.slice(0, k).trimEnd())
            segment = segment.slice(k).trimStart()
        }
    }
    return lines
}
function textBox(box, text, inner, fixedHeight = 0) {
    box.lines = wrap(text, box.font, inner)
    box.lineHeight = lineHeight[box.font]
    box.h = fixedHeight || box.lines.length * box.lineHeight + box.py * 2
    return box
}
function textual(node) {
    return inline.has(node.type) && !node.props.onClick && !node.props.style
}
export function layout(node, available, parent = {}) {
    const {type, props} = node
    const style = props.style || {}, input = type === 'input' || type === 'textarea'
    const button = type === 'button', checkbox = input && props.type === 'checkbox'
    const font = chooseFont(style, defaults[type] ?? parent.font ?? BODY)
    const w = Math.max(1, Math.min(available, px(style.width, available, available)))
    const pad = px(style.padding, 0)
    const py = Math.min(300, px(style.paddingVertical, pad))
    const pxl = Math.min(Math.floor(w / 2), px(style.paddingHorizontal, pad))
    const tint = button ? 0xffffff : type === 'small' ? muted : type === 'a' ? accent : parent.color ?? ink
    let bg = button ? (node.disabled ? 0x94a5bc : accent) : (input ? 0xffffff : null)
    bg = color(style.backgroundColor ?? style.background, bg)
    const radius = px(style.borderRadius, button || input ? 9 : 0)
    const box = {x:0, y:0, w, h:0, type, font, bg, px:pxl, py, radius,
        color:color(style.color, tint), align:style.textAlign ?? parent.align ?? 'left',
        children:[], node, disabled:node.disabled, input, button, checkbox,
        border:color(style.borderColor, input ? 0xc1cfe4 : null)}
    const inner = Math.max(1, w - 2 * pxl)
    const children = node.children.filter(visible)
    if (input) {
        box.h = px(style.height, 38)
        box.px = pxl || 11
        box.placeholder = props.placeholder
        return box
    }
    if (type === 'hr') {
        box.bg ??= 0xd9e2f0
        box.h = 1
        return box
    }
    if (type === 'progress') {
        box.h = px(style.height, 9)
        box.ratio = limit((+props.value || 0) / (+props.max || 1), 1)
        box.bg ??= 0xe4ebf6
        box.color = color(style.color, accent)
        return box
    }
    if (button || type === '#text' || type === 'br' ||
         (children.length && children.every(textual) && style.display !== 'flex')) {
        const text = flatten(node)
        if (button) {
            box.w = Math.min(w, px(style.width, Math.max(78, measure(text,font) + 36), available))
            box.align = 'center'
            box.px = 8
            return textBox(box, text, Math.max(1, box.w - 16), px(style.height, 38))
        }
        return textBox(box, text, inner, px(style.height, 0))
    }
    const row = style.flexDirection === 'row' ||
        (style.display === 'flex' && style.flexDirection !== 'column')
    const gap = px(style.gap, type === 'ul' || type === 'ol' ? 5 : 10)
    let next = 0, high = 0, lineStart = 0
    const alignRow = () => {
        const n = box.children.length - lineStart
        if (n <= 0) return
        const extra = Math.max(0,inner - next + gap)
        for (let j = 0; j < n; j++) {
            const child = box.children[j+lineStart]
            if (style.alignItems === 'center') child.y += (high - child.h) >> 1
            if (style.justifyContent === 'space-between' && n > 1)
                child.x += Math.floor(j * extra / (n - 1))
            else if (style.justifyContent === 'center') child.x += extra >> 1
            else if (style.justifyContent === 'flex-end') child.x += extra
        }
    }
    box.h = py
    for (const child of children) {
        let cw = inner
        if (row && !child.props.style?.width) {
            if (child.type === 'input' || child.type === 'textarea') cw = Math.min(220, inner)
            else if (child.type !== 'button' && (inline.has(child.type) || !child.children.length))
                cw = Math.min(inner, measure(flatten(child), font) + 10)
            else if (child.type !== 'button')
                cw = Math.max(1, Math.floor((inner - gap * (children.length - 1)) / children.length))
        }
        const item = layout(child, cw, box)
        if (row) {
            if (next > 0 && next + item.w > inner) {
                alignRow()
                box.h += high + gap
                high = next = 0
                lineStart = box.children.length
            }
            item.x = pxl + next
            item.y = box.h
            next += item.w + gap
            high = Math.max(high, item.h)
        } else {
            item.x = pxl
            if (style.alignItems === 'center') item.x += (inner - item.w) >> 1
            else if (style.alignItems === 'flex-end') item.x += inner - item.w
            if (box.children.length) box.h += gap
            item.y = box.h
            box.h += item.h
        }
        box.children.push(item)
    }
    if (row) { alignRow(); box.h += high }
    box.h = Math.max(box.h + py, px(style.minHeight, 0), px(style.height, 0))
    return box
}

function drawInput(c, b, active, x, y) {
    const {node, font} = b
    const mid = y + (b.h >> 1)
    if (b.checkbox) {
        c.rect(x + 10, mid-9, 18, 18, node.checked ? accent : 0xa3b1ca, 5)
        if (node.checked) c.text(x+14,mid-6,'x',0xffffff,BOLD)
        c.text(x+37,mid-6,node.props['aria-label'] ?? node.value,b.color,font,b.w-48)
        return
    }
    const secret = node.props.type === 'password'
    const value = secret ? '*'.repeat(node.value.length) : node.value
    const end = b.w - 2 * b.px - 3
    const start = Math.max(0, value.length - Math.max(0, end))
    let label = value.slice(start)
    let width = measure(label, font)
    while (label && width > end) {
        width -= measure(label[0],font)
        label = label.slice(1)
    }
    c.text(x+b.px, mid-6, value ? label : b.placeholder ?? '', value ? b.color : 0x788ca5, font, end)
    if (active) c.rect(x+b.px+width+1,mid-9,2,18,accent)
}
export function paint(c, box, focused, scroll) {
    const targets = [], controls = []
    function draw(b, x, y) {
        x += b.x; y += b.y
        const node = b.node
        const active = node === focused
        const hot = b.button || b.input || node.props.onClick || node.props.onKeyDown ||
                    node.props.tabIndex != null
        if (hot && !b.disabled) {
            const bounds = {node, x, y, w:b.w, h:b.h}
            targets.push(bounds)
            if (node.props.tabIndex !== -1) controls.push(bounds)
        }
        if (y + b.h >= 0 && y < HEIGHT) {
            if (active) c.rect(x-3,y-3,b.w+6,b.h+6,0x91b7fb,b.radius+3)
            if (b.border != null) c.rect(x-1,y-1,b.w+2,b.h+2,active ? accent : b.border,b.radius+1)
            if (b.bg != null) c.rect(x,y,b.w,b.h,b.bg,b.radius)
            if (b.input) drawInput(c,b,active,x,y)
            if (b.type === 'progress') c.rect(x,y,Math.round(b.w*b.ratio),b.h,b.color,b.radius)
            if (b.lines) {
                const total = b.lineHeight*b.lines.length
                let pos = y + Math.max(0, (b.h-total)>>1) + 3
                for (const line of b.lines) {
                    let left = x + b.px
                    if (b.align === 'center') left = x+((b.w-measure(line,b.font))>>1)
                    if (b.align === 'right') left = x+b.w-b.px-measure(line,b.font)
                    if (pos+b.lineHeight >= 0 && pos < HEIGHT && pos < y+b.h)
                        c.text(left,pos,line,b.color,b.font,b.w-b.px)
                    pos += b.lineHeight
                }
            }
        }
        for (const child of b.children) draw(child,x,y)
    }
    c.clear(0xffffff)
    draw(box,0,-scroll)
    if (box.h > HEIGHT) {
        const h = Math.max(12, Math.round(HEIGHT*HEIGHT/box.h))
        c.rect(WIDTH-5, Math.round(scroll*(HEIGHT-h)/(box.h-HEIGHT)),4,h,0x95aace,2)
    }
    return {targets, controls}
}

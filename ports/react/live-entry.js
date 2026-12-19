// SPDX-License-Identifier: GPL-2.0-only
import {report} from './timers'
import {mount} from './host'
import {entry} from './loader'
import {layout, paint} from './layout'
import {Canvas, CLICK, KEY, WIDTH, HEIGHT} from '../../sdk/window/aster.mjs'

const root = {type:'root', children:[], props:{style:{padding:18, gap:10}}}
const keys = {
    8:'Backspace',9:'Tab',10:'Enter',
    128:'ArrowLeft',129:'ArrowRight',130:'ArrowUp',131:'ArrowDown',
    132:'Delete',133:'Home',134:'End',148:'PageUp',149:'PageDown'
}

function event(node, kind, raw) {
    const e = {
        type: kind.slice(2).toLowerCase(), target: node,
        key: keys[raw.key] ?? (raw.key >= 32 && raw.key <= 126 ? String.fromCharCode(raw.key) : ''),
        keyCode: raw.key, ctrlKey: !!(raw.modifiers & 2), shiftKey: !!(raw.modifiers & 1),
        altKey: !!(raw.modifiers & 4), clientX: raw.x, clientY: raw.y,
        defaultPrevented: false, stopped: false,
        preventDefault() { this.defaultPrevented = true },
        stopPropagation() { this.stopped = true },
    }
    for (let n = node; n && !e.stopped; n = n.parent) {
        e.currentTarget = n
        if (typeof n.props[kind] === 'function') n.props[kind](e)
    }
    return e
}
class AsterView {
    constructor() {
        this.canvas = new Canvas()
        this.targets = []
        this.controls = []
        this.scroll = 0
        this.height = HEIGHT
        this.focused = null
        this.scheduled = false
    }
    schedule() {
        if (this.scheduled) return
        this.scheduled = true
        queueMicrotask(() => this.draw())
    }
    draw() {
        this.scheduled = false
        const tree = layout(root,WIDTH)
        this.height = tree.h
        this.scroll = Math.max(0, Math.min(this.scroll,tree.h-HEIGHT))
        const draw = () => paint(this.canvas,tree,this.focused,this.scroll)
        let frame = draw()
        if (this.focused) {
            const item = frame.targets.find(b => b.node === this.focused)
            if (!item) this.focused = null
            else if (this.reveal) {
                const offset = item.y < 6 ? item.y-6 : Math.max(0,item.y+item.h-HEIGHT+6)
                if (offset) {
                    this.scroll = Math.max(0, Math.min(this.scroll + offset,tree.h-HEIGHT))
                    frame = draw()
                }
            }
        }
        this.reveal = false
        this.targets = frame.targets
        this.controls = frame.controls
        this.canvas.present()
    }
    focus(node) {
        if (this.focused === node || node?.disabled) return
        const last = this.focused
        this.focused = node
        this.reveal = true
        if (last) event(last,'onBlur',{})
        if (node) event(node,'onFocus',{})
        this.schedule()
    }
    move(reverse) {
        const count = this.controls.length
        if (!count) return
        const here = this.controls.findIndex(c => c.node === this.focused)
        const index = here < 0 ? (reverse ? count-1 : 0) : (here + (reverse ? -1 : 1) + count) % count
        this.focus(this.controls[index].node)
    }
    activate(node, raw) {
        if (!node || node.disabled) return
        this.focus(node)
        if (event(node, 'onClick', raw).defaultPrevented) return
        if (node.type === 'input' && node.props.type === 'checkbox' && !node.props.readOnly) {
            node.checked = !node.checked
            event(node, 'onChange', raw)
            this.schedule()
        }
        if (node.type === 'button' && (node.props.type ?? 'submit') === 'submit') this.submit(node,raw)
    }
    submit(node,raw) {
        while (node && node.type !== 'form') node = node.parent
        if (node) event(node, 'onSubmit',raw)
    }
    dispatch(raw) {
        const {type,key,x,y} = raw
        if (type === CLICK) {
            const dest = [...this.targets].reverse().find(b =>
                x >= b.x && y >= b.y && x < b.x+b.w && y < b.y+b.h)
            if (!dest) this.focus(null)
            else this.activate(dest.node,raw)
            return
        }
        if (type !== KEY) return
        const node = this.focused ?? this.controls[0]?.node ?? root.children[0]
        const down = event(node, 'onKeyDown',raw)
        if (down.defaultPrevented) return
        if (key === 9) return this.move(down.shiftKey)
        if (key === 148 || key === 149 || key === 130 || key === 131) {
            this.scroll += (key === 148 || key === 130 ? -1 : 1)*(key >= 148 ? 210 : 32)
            return this.schedule()
        }
        if (!node || node.disabled) return
        if (node.type === 'textarea' || (node.type === 'input' && node.props.type !== 'checkbox')) {
            if (!this.focused) this.focus(node)
            if (key === 10) return this.submit(node,raw)
            if (node.props.readOnly || down.ctrlKey || down.altKey) return
            if (key === 8) node.value = node.value.slice(0, -1)
            else if (key >= 32 && key < 127 && node.value.length < (node.props.maxLength ?? 4096))
                node.value += String.fromCharCode(key)
            else return
            event(node, 'onInput',raw)
            event(node, 'onChange',raw)
            this.schedule()
        } else if (key === 10 || key === 32) this.activate(node, raw)
    }
}

try {
    const app = entry(true)
    const view = new AsterView()
    const batch = mount(root, view, app)
    view.canvas.listen(raw => {
        try {
            batch(() => view.dispatch(raw))
            const node = view.focused
            if (node?.props.value != null) node.value = String(node.props.value)
            if (node?.props.checked != null) node.checked = !!node.props.checked
        } catch (e) { report(e) }
    })
} catch (e) { report(e) }

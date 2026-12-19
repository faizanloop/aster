// SPDX-License-Identifier: GPL-2.0-only
// Install timers before the React scheduler checks the global environment.
// QuickJS uses the kernel's monotonic clock and poll, including while idle.
export function report(e) {
    console.log(String(e))
    std.exit(1)
}
globalThis.setTimeout = (fn, ms = 0, ...args) => os.setTimeout(() => {
    try { fn(...args) } catch (e) { report(e) }
}, Math.max(0, Math.round(ms)))
globalThis.clearTimeout = id => { if (typeof id === 'number') os.clearTimeout(id) }
globalThis.setInterval = (fn, ms, ...args) => {
    const interval = {running: true}
    const tick = () => {
        if (interval.running) {
            interval.id = setTimeout(tick, Math.max(10, ms))
            fn(...args)
        }
    }
    interval.id = setTimeout(tick, Math.max(10, ms))
    return interval
}
globalThis.clearInterval = interval => {
    if (interval) {
        interval.running = false
        clearTimeout(interval.id)
    }
}
globalThis.requestAnimationFrame = fn => setTimeout(() => fn(os.now()), 20)
globalThis.cancelAnimationFrame = clearTimeout
globalThis.queueMicrotask = fn => Promise.resolve().then(fn).catch(report)
if (typeof console.error !== 'function') console.error = console.log

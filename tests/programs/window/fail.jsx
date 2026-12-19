// SPDX-License-Identifier: GPL-2.0-only
export default function App() {
    const stop = () => { throw new RangeError('selection out of range') }
    return <button onClick={stop}>Process value</button>
}

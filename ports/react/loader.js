// SPDX-License-Identifier: GPL-2.0-only
// QuickJS entry point. JSX and TypeScript are transformed inside Aster.
// React and its server renderer run without a browser or a host service.
import React from 'react'
import {renderToStaticMarkup, renderToString} from './node_modules/react-dom/cjs/react-dom-server-legacy.browser.production.min.js'
import {transform} from 'sucrase'
import * as graphics from '../../sdk/window/aster.mjs'

const cache = new Map()
const suffixes = ['', '.js', '.jsx', '.ts', '.tsx', '.json']
function resolve(name) {
    // Aster Home is flat. No implicit access to unselected Home files.
    if (!/^\.\/[a-zA-Z0-9_-][a-zA-Z0-9_.-]*$/.test(name))
        throw new Error('Module unavailable: ' + name)
    const base = '/work/' + name.slice(2)
    for (const suffix of suffixes) {
        const path = base + suffix
        if (cache.has(path)) return cache.get(path).exports
        const source = std.loadFile(path)
        if (source != null) return evaluate(path, source, false)
    }
    throw new Error('Include ' + name + ' in the project inputs.')
}
function modules(name) {
    if (name === 'react') return React
    if (name === 'aster' || name === '/lib/aster.mjs') return graphics
    if (name === 'react-dom/server') return {renderToStaticMarkup, renderToString}
    return resolve(name)
}
function evaluate(path, input, rootComponent) {
    const module = {exports: {}}
    cache.set(path, module)
    if (path.endsWith('.json')) {
        module.exports = JSON.parse(input)
        return module.exports
    }
    const typed = /\.tsx?$/.test(path)
    const jsx = !path.endsWith('.ts')
    const transforms = ['imports']
    if (typed) transforms.push('typescript')
    if (jsx) transforms.push('jsx')
    if (rootComponent && /^\s*</.test(input))
        input = 'export default (' + input.replace(/;\s*$/, '') + ')'
    let code
    try {
        code = transform(input, {transforms, filePath: path, production: true}).code
    } catch (err) {
        if (err.loc) console.log(path + ':' + err.loc.line + ':' + (err.loc.column + 1))
        throw err
    }
    const factory = new Function('React', 'require', 'exports', 'module', '__filename', '__dirname',
        code + '\nreturn typeof App === "undefined" ? null : App')
    const App = factory(React, modules, module.exports, module, path, '/work')
    if (rootComponent) {
        return module.exports.default ||
            (typeof module.exports === 'function' ? module.exports : App)
    }
    return module.exports
}

export function entry(interactive = false) {
    // Hide the transpiler command line from application code.
    globalThis.scriptArgs = scriptArgs.slice(1)
    const path = scriptArgs[0]
    const source = std.loadFile(path)
    if (source == null) throw new Error('Cannot read ' + path)
    const componentMode = interactive || !path.endsWith('.ts')
    const result = evaluate(path, source, componentMode)
    if (!componentMode) return null
    if (result == null) throw new Error('Define App, export a default component or enter JSX.')
    return React.isValidElement(result) ? result : React.createElement(result)
}
export {renderToStaticMarkup}

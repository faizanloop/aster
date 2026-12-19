// SPDX-License-Identifier: GPL-2.0-only
import {entry, renderToStaticMarkup} from './loader'
try {
    const element = entry()
    if (element) console.log(renderToStaticMarkup(element))
} catch (e) {
    console.log(String(e))
    std.exit(1)
}

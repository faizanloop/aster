// SPDX-License-Identifier: GPL-2.0-only
import Reconciler from 'react-reconciler'
import {DefaultEventPriority, LegacyRoot} from 'react-reconciler/constants'

// React owns component state. These host nodes have no access to the OS UI.
// Reparenting moves a node, preserving its local focus and input state.
function remove(parent, node) {
    const index = parent.children.indexOf(node)
    if (index >= 0) parent.children.splice(index, 1)
    node.parent = null
}
function insert(parent, node, before = null) {
    if (node.parent) remove(node.parent, node)
    const index = before ? parent.children.indexOf(before) : -1
    parent.children.splice(index < 0 ? parent.children.length : index, 0, node)
    node.parent = parent
}
function setProps(node, props, initial) {
    node.props = props
    if (props.value != null || initial) node.value = String(props.value ?? props.defaultValue ?? '')
    if (props.checked != null || initial) node.checked = !!(props.checked ?? props.defaultChecked)
    node.disabled = !!props.disabled
    node.name = props.name
    node.id = props.id
}
function hide(node) { node.hidden = true }
function reveal(node) { node.hidden = false }
const noop = () => {}
export function mount(root, view, element) {
    const renderer = Reconciler({
        isPrimaryRenderer: true,
        supportsMutation: true,
        supportsPersistence: false,
        supportsHydration: false,
        getRootHostContext: () => ({}),
        getChildHostContext: parent => parent,
        getPublicInstance: node => node,
        getCurrentEventPriority: () => DefaultEventPriority,
        scheduleTimeout: setTimeout,
        cancelTimeout: clearTimeout,
        noTimeout: -1,
        supportsMicrotasks: true,
        scheduleMicrotask: queueMicrotask,
        prepareForCommit: () => null,
        resetAfterCommit: () => view.schedule(),
        createInstance(type, props) {
            const node = {type, children: [], parent: null}
            setProps(node, props, true)
            node.focus = () => view.focus(node)
            node.blur = () => view.focus(null)
            return node
        },
        createTextInstance: value => ({type: '#text', value, children: [], props: {}}),
        appendInitialChild: insert,
        appendChild: insert,
        appendChildToContainer: insert,
        insertBefore: insert,
        insertInContainerBefore: insert,
        removeChild: remove,
        removeChildFromContainer: remove,
        shouldSetTextContent: () => false,
        resetTextContent(parent) { parent.children.length = 0 },
        clearContainer(parent) { parent.children.length = 0 },
        finalizeInitialChildren: (_, type, props) => !!props.autoFocus,
        commitMount: node => view.focus(node),
        prepareUpdate: (_, type, a, b) => a !== b,
        commitUpdate(node, payload, type, oldProps, newProps) {
            setProps(node, newProps, false)
        },
        commitTextUpdate(node, oldValue, value) { node.value = value },
        hideInstance: hide, hideTextInstance: hide,
        unhideInstance: reveal, unhideTextInstance: reveal,
        preparePortalMount: noop,
        detachDeletedInstance: noop,
        beforeActiveInstanceBlur: noop,
        afterActiveInstanceBlur: noop,
    })
    const container = renderer.createContainer(root, LegacyRoot, null, false, null, 'aster-',
        e => console.log(String(e)), null)
    renderer.updateContainer(element, container, null, null)
    return handler => renderer.batchedUpdates(handler)
}

# SPDX-License-Identifier: GPL-2.0-only
"""A small CPython source debugger for Aster's line console.

Runs in the same sandbox as the program. An expression or conditional
breakpoint executes with that program's authority and may have side effects.
"""
import bdb
import linecache
import os
import reprlib
import sys
import traceback
import types

HELP = """n  next       s  step into     c  continue    r  finish
l  source     w  stack         u  up          d  down
p EXPR        locals           watch EXPR     unwatch
b LINE [if EXPR]  or  b FILE.py:LINE         b  list
clear LINE    clear all        q  quit        h  help"""
POST = """Inspect with p EXPR, locals, l, w, u or d. Use q to end."""
short = reprlib.Repr()
short.maxstring = short.maxother = 124


def project(frame):
    return frame.f_code.co_filename.startswith('/work/')


def where(frame, line):
    return f"{frame.f_code.co_filename}:{line} in {frame.f_code.co_name}"


def source(name, line):
    return linecache.getline(name, line).rstrip()


def evaluate(text, frame):
    value = eval(text, frame.f_globals, frame.f_locals)
    return short.repr(value)


def location(s, current):
    name, sep, n = s.rpartition(':')
    if not sep:
        name = current
    name = os.path.abspath(name)
    if not name.startswith('/work/') or not n.isdigit() or not 1 <= int(n) <= 32768:
        raise ValueError("Use a line number or a selected file and line")
    return name, int(n)


class Inspector(bdb.Bdb):
    def __init__(self, filename, lines):
        super().__init__()
        self.first_stop = True
        self.abort = False
        self.watches = []
        self.previous = 'n'
        self.start_at_break = False
        for line in lines:
            result = self.set_break(filename, line)
            if result:
                print(result)
            else:
                self.start_at_break = True

    def dispatch_call(self, frame, arg):
        if not project(frame):
            return None
        return super().dispatch_call(frame, arg)

    def user_line(self, frame):
        if self.first_stop:
            self.first_stop = False
            if self.start_at_break and not self.get_break(frame.f_code.co_filename, frame.f_lineno):
                self.set_continue()
                return
        stack = []
        f = frame
        while f is not None and f is not self.botframe:
            if project(f):
                stack.append((f, f.f_lineno))
            f = f.f_back
        self.interact(stack)

    def user_return(self, frame, result):
        if frame.f_code.co_name != '<module>':
            print(f'{frame.f_code.co_name} returned {short.repr(result)}')

    def set_point(self, arg, name):
        if not arg:
            for file, lines in self.get_all_breaks().items():
                for n in sorted(lines):
                    for point in self.get_breaks(file, n):
                        print(f'{file}:{n}' + (' if ' + point.cond if point.cond else ''))
            if not self.breaks:
                print("No breakpoints")
            return
        place, _, condition = arg.partition(' if ')
        file, n = location(place, name)
        if condition:
            compile(condition, '<condition>', 'eval')
        result = self.set_break(file, n, cond=condition or None)
        print(result or f'Breakpoint at {file}:{n}')

    def interact(self, stack, post=False):
        index = 0
        announce = True
        while True:
            frame, n = stack[index]
            file = frame.f_code.co_filename
            if announce:
                print('Paused at ' + where(frame, n))
                print(f'{n:4}  {source(file,n)}')
                for expr in self.watches:
                    try:
                        print(f'{expr} = {evaluate(expr,frame)}')
                    except Exception as error:
                        print(f'{expr}   {type(error).__name__}')
                announce = False
            try:
                # Code highlights this position only for its matching source
                # revision. The line console remains usable without the editor.
                mode = "inspect" if post else "debug"
                raw = input(f"{mode} {os.path.basename(file)}:{n} > ").strip()
            except EOFError:
                raw = 'q'
            cmd, _, arg = (raw or self.previous).partition(' ')
            arg = arg.strip()
            try:
                if cmd in ('q','quit','exit'):
                    if not post:
                        self.abort = True
                        self.set_quit()
                    return
                if cmd in ('h', 'help', '?'):
                    print(POST if post else HELP)
                elif cmd in ('p', 'print'):
                    print(evaluate(arg, frame))
                elif cmd == 'locals':
                    values = [(k,v) for k,v in frame.f_locals.items() if not k.startswith('__')]
                    for k,v in values[:32]:
                        print(f'{k} = {short.repr(v)}')
                    if not values:
                        print("No local values yet")
                    if len(values) > 32:
                        print("Showing 32 names. Use p NAME for others.")
                elif cmd == 'watch' and arg:
                    if len(self.watches) >= 6:
                        print("Up to six watches. Use unwatch to clear.")
                    else:
                        self.watches.append(arg)
                        announce = True
                elif cmd == 'unwatch':
                    self.watches.clear()
                    print("Watches cleared")
                elif cmd in ('l', 'list'):
                    for j in range(max(1, n-3),n+4):
                        line = linecache.getline(file,j)
                        if line:
                            print(f'{"->" if j == n else "  "}{j:4}  {line.rstrip()}')
                elif cmd in ('w', 'where', 'stack'):
                    for i, (caller, line) in enumerate(stack[:24]):
                        print(('-> ' if i == index else '   ') + where(caller, line))
                elif cmd in ('u','up','d','down'):
                    delta = 1 if cmd in ('u','up') else -1
                    if 0 <= index+delta < len(stack):
                        index += delta
                        announce = True
                    else:
                        print("No further frame")
                elif post:
                    print(POST)
                elif cmd in ('b','break'):
                    self.set_point(arg, file)
                elif cmd in ('clear','cl'):
                    err = self.clear_all_breaks() if arg == 'all' else self.clear_break(*location(arg,file))
                    print(err or 'Cleared')
                elif cmd in ('s','step','n','next','r','return','finish','c','continue'):
                    self.previous = cmd
                    if cmd in ('c','continue'):
                        self.set_continue()
                    elif cmd in ('s','step'):
                        self.set_step()
                    elif cmd in ('r','return','finish'):
                        self.set_return(frame)
                    else:
                        self.set_next(frame)
                    return
                else:
                    print("Unknown command. Type h for help.")
            except Exception as e:
                print(f'{type(e).__name__}: {e}')


def start():
    _, lines, path, *args = sys.argv
    sys.argv[:] = [path, *args]
    sys.path.insert(0, '/work')
    main = types.ModuleType('__main__')
    main.__file__ = path
    main.__builtins__ = __builtins__
    sys.modules['__main__'] = main
    try:
        with open(path, 'rb') as f:
            code = compile(f.read(), path, 'exec', dont_inherit=True)
    except SyntaxError as exc:
        traceback.print_exception(exc, limit=0)
        return 1
    debugger = Inspector(path, [int(n) for n in lines.split(',') if n])
    print("Python debugger   /   n next   s step   c continue   h help")
    try:
        debugger.run(code, main.__dict__)
    except Exception as error:
        stack = []
        tb = error.__traceback__
        while tb:
            if project(tb.tb_frame):
                stack.append((tb.tb_frame,tb.tb_lineno))
            tb = tb.tb_next
        if stack:
            print(f'{type(error).__name__}: {error}')
            print("Post-mortem. " + POST)
            debugger.interact(stack[::-1], post=True)
            f,n = stack[-1]
            print('Error at ' + where(f,n))
        print(f'{type(error).__name__}: {error}')
        return 1
    if debugger.abort:
        print('Debugging cancelled')
        return 4
    print('Debug session finished')
    return 0


if __name__ == '__main__':
    raise SystemExit(start())

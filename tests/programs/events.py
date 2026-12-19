# SPDX-License-Identifier: GPL-2.0-only
import asyncio
import os
import socket
import select
import threading
import time


def send(fd):
    time.sleep(.07)
    for n in range(64):
        assert os.write(fd, bytes([n]) * 415) == 415
    os.close(fd)


a, b = os.pipe()
assert select.select([a], [], [], .02) == ([], [], [])
thread = threading.Thread(target=send, args=(b,))
thread.start()
assert select.select([a], [], [], 2)[0] == [a]
data = bytearray()
while piece := os.read(a, 333):
    data.extend(piece)
thread.join()
os.close(a)
assert len(data) == 26560 and sum(data) == 836640 and data[-1] == 63
print("pipe", len(data), sum(data))

a, b = socket.socketpair()
b.setblocking(False)
try:
    b.recv(42)
    raise AssertionError("expected EAGAIN")
except BlockingIOError:
    pass
poll = select.poll()
poll.register(b, select.POLLIN)
with select.epoll() as ep:
    ep.register(b, select.EPOLLIN)
    assert not ep.poll(.02) and not poll.poll(20)
    a.sendall(b"pine")
    assert ep.poll(.2) and poll.poll(200)
    assert b.recv(4, socket.MSG_PEEK) == b.recv(4) == b"pine"
    ep.unregister(b)
b.send(b"oak")
assert a.recv(20) == b"oak"
a.close()
assert b.recv(56) == b""
b.close()


async def square(n):
    await asyncio.sleep(.055)
    return n*n


async def run():
    values = await asyncio.gather(*(square(i) for i in range(5, 13)))
    return await asyncio.to_thread(sum, values)


print("async squares", asyncio.run(run()))

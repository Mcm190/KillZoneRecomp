#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A virtual gamepad (an Xbox 360 pad through /dev/uinput) for tests of what only a real controller reaches: SDL's
button events, so the overlay's menus and shortcuts. drive.py's pad file goes into the game's pad sampling instead.

  vpad.py serve <fifo>          creates the pad and follows the commands written to the fifo, until "quit"
  echo "back+start 0.15" > <fifo>      buttons held together for a time (then a pause as long as the second number)
  echo "start>back 0.03 0.15" > <fifo> the first button, 30 ms later the second too, both held 150 ms
"""
import fcntl
import os
import struct
import sys
import time

EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
UI_SET_EVBIT, UI_SET_KEYBIT, UI_SET_ABSBIT = 0x40045564, 0x40045565, 0x40045567
UI_DEV_SETUP, UI_ABS_SETUP, UI_DEV_CREATE, UI_DEV_DESTROY = 0x405c5503, 0x401c5504, 0x5501, 0x5502
BUTTONS = {'cross': 0x130, 'circle': 0x131, 'square': 0x133, 'triangle': 0x134, 'l1': 0x136, 'r1': 0x137,
           'back': 0x13a, 'start': 0x13b, 'guide': 0x13c, 'l3': 0x13d, 'r3': 0x13e}
HAT = {'up': (0x11, -1), 'down': (0x11, 1), 'left': (0x10, -1), 'right': (0x10, 1)}
AXES = {'l2': (0x02, 255), 'r2': (0x05, 255), 'lsup': (0x01, -32768), 'lsdown': (0x01, 32767),
        'lsleft': (0x00, -32768), 'lsright': (0x00, 32767), 'rsleft': (0x03, -32768), 'rsright': (0x03, 32767)}


class Pad:
    def __init__(self):
        self.fd = os.open('/dev/uinput', os.O_WRONLY | os.O_NONBLOCK)
        for bit in (EV_KEY, EV_ABS):
            fcntl.ioctl(self.fd, UI_SET_EVBIT, bit)
        for code in BUTTONS.values():
            fcntl.ioctl(self.fd, UI_SET_KEYBIT, code)
        for code, low, high in ((0, -32768, 32767), (1, -32768, 32767), (2, 0, 255), (3, -32768, 32767),
                                (4, -32768, 32767), (5, 0, 255), (0x10, -1, 1), (0x11, -1, 1)):
            fcntl.ioctl(self.fd, UI_SET_ABSBIT, code)
            fcntl.ioctl(self.fd, UI_ABS_SETUP, struct.pack('<HHiiiiii', code, 0, 0, low, high, 0, 0, 0))
        name = b'Microsoft X-Box 360 pad'
        fcntl.ioctl(self.fd, UI_DEV_SETUP, struct.pack('<HHHH80sI', 3, 0x045e, 0x028e, 0x0110, name, 0))
        fcntl.ioctl(self.fd, UI_DEV_CREATE)

    def event(self, kind, code, value):
        os.write(self.fd, struct.pack('<qqHHi', 0, 0, kind, code, value))

    def put(self, name, down):
        if name in BUTTONS:
            self.event(EV_KEY, BUTTONS[name], int(down))
        else:
            code, value = (HAT.get(name) or AXES[name])
            self.event(EV_ABS, code, value if down else 0)
        self.event(EV_SYN, 0, 0)

    def play(self, text):
        names, *times = text.split()
        times = [float(t) for t in times]
        if '>' in names:  # one after the other, both held
            first, second = names.split('>')
            self.put(first, True)
            time.sleep(times[0])
            names, times = [first, second], times[1:]
            self.put(second, True)
        else:
            names = names.split('+')
            for name in names:
                self.put(name, True)
        time.sleep(times[0] if times else 0.1)
        for name in names:
            self.put(name, False)
        time.sleep(times[1] if len(times) > 1 else 0.25)

    def close(self):
        fcntl.ioctl(self.fd, UI_DEV_DESTROY)
        os.close(self.fd)


def main():
    if len(sys.argv) != 3 or sys.argv[1] != 'serve':
        sys.exit(__doc__)
    fifo = sys.argv[2]
    if not os.path.exists(fifo):
        os.mkfifo(fifo)
    pad = Pad()
    try:
        while True:
            with open(fifo) as commands:
                for line in commands:
                    if line.strip() == 'quit':
                        return
                    if line.strip():
                        pad.play(line.strip())
    except KeyboardInterrupt:
        pass
    finally:
        pad.close()
        os.unlink(fifo)


if __name__ == '__main__':
    main()

"""Linux USB2FDCAN SDK. One reader per port. Packet payload excludes header and CRC."""
import fcntl
import getpass
import os
import select
import socket
import struct
import termios
import time
import tty

SIZES = (*range(9), 12, 16, 20, 24, 32, 48, 64)
SPEEDS = ("500 kbit/s", "1 Mbit/s", "2 Mbit/s", "4 Mbit/s", "5 Mbit/s")


def crc_entry(x):
    for _ in range(8):
        x = (x >> 1) ^ (0x8c if x & 1 else 0)
    return x


TABLE = tuple(map(crc_entry, range(256)))


def packet(body):
    crc = 255
    for x in body:
        crc = TABLE[crc ^ x]
    return body + bytes([crc])


class Decoder:
    def __init__(self, include_tx=False):
        self.include_tx = include_tx
        self.buffer = bytearray()
        self.crc_errors = 0

    def feed(self, chunk):
        self.buffer.extend(chunk)
        buf = self.buffer
        offset = 0
        messages = []
        while offset < len(buf):
            tag = buf[offset]
            if tag == 0xa9 or (self.include_tx and tag == 0xa8):
                if len(buf) - offset < 8:
                    break
                dlc = buf[offset + 7]
                if dlc >= len(SIZES) or buf[offset+6] > 1 or buf[offset+1] not in (1, 2):
                    offset += 1
                    continue
                size = 9 + SIZES[dlc]
            elif tag in (0xab, 0xa5, 0xa7):
                size = 5 if tag == 0xa7 else 4
            else:
                offset += 1
                continue
            if len(buf) - offset < size:
                break
            body = bytes(buf[offset:offset+size-1])
            if packet(body)[-1] != buf[offset+size-1]:
                self.crc_errors += 1
                offset += 1
                continue
            messages.append(body)
            offset += size
        del buf[:offset]
        return messages


class Port:
    def __init__(self, path):
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            fcntl.flock(self.fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            tty.setraw(self.fd)
            attr = termios.tcgetattr(self.fd)
            attr[4] = attr[5] = termios.B4000000
            termios.tcsetattr(self.fd, termios.TCSANOW, attr)
            self.decoder = Decoder()
        except BaseException:
            self.close()
            raise

    def close(self):
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1

    def write(self, body):
        data = memoryview(packet(body))
        deadline = time.monotonic() + 0.25
        while data:
            if not select.select([], [self.fd], [], max(0, deadline-time.monotonic()))[1]:
                raise TimeoutError("串口写超时")
            try:
                count = os.write(self.fd, data)
            except BlockingIOError:
                continue
            data = data[count:]

    def receive(self, timeout=0):
        if not select.select([self.fd], [], [], timeout)[0]:
            return []
        data = os.read(self.fd, 65536)
        if not data:
            raise OSError("串口已断开")
        return self.decoder.feed(data)

    def send(self, ch, identifier, extended, data):
        if ch not in (1, 2) or not 0 <= identifier <= (0x1fffffff if extended else 0x7ff):
            raise ValueError("通道或 CAN ID 超出范围")
        if len(data) not in SIZES:
            raise ValueError("无效数据长度，可选 0–8、12、16、20、24、32、48、64 字节")
        self.write(struct.pack("<BBIBB", 0xa8, ch, identifier, extended, SIZES.index(len(data))) + data)

    def configure(self, ch, mode, nominal, data_rate):
        if ch not in (1, 2) or mode not in range(3) or nominal not in (0, 1):
            raise ValueError("通道、模式或仲裁速率无效")
        if data_rate not in range(5) or (mode != 2 and data_rate != nominal):
            raise ValueError("无 BRS 时，数据段和仲裁段速率必须相同")
        self.write(bytes([0xaa, ch, mode, data_rate, nominal]))

    def read_config(self, ch):
        if ch not in (1, 2):
            raise ValueError("无效通道")
        self.write(bytes([0xa6, ch]))

def subscribe(device="/dev/ttyACM0", channel=None):
    """Yield (channel, direction, id, extended, payload) while the Qt port is connected."""
    runtime = os.environ.get("XDG_RUNTIME_DIR", f"/tmp/runtime-{getpass.getuser()}")
    endpoint = os.path.join(runtime, "dinglab-" + os.path.basename(os.path.realpath(device)) + ".sock")
    decoder = Decoder(include_tx=True)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
        client.connect(endpoint)
        while chunk := client.recv(65536):
            for body in decoder.feed(chunk):
                if channel is None or body[1] == channel:
                    yield (body[1], "RX" if body[0] == 0xa9 else "TX",
                           int.from_bytes(body[2:6], "little"), bool(body[6]), body[8:])

import struct

_HEADER = struct.Struct('>I')


def frame(payload: bytes) -> bytes:
    return _HEADER.pack(len(payload)) + payload


class FrameDecoder:
    """Splits a byte stream into length-prefixed messages."""

    def __init__(self):
        self._buf = bytearray()

    def feed(self, data: bytes) -> list:
        self._buf += data
        payloads = []
        while len(self._buf) >= _HEADER.size:
            (length,) = _HEADER.unpack_from(self._buf, 0)
            end = _HEADER.size + length
            if len(self._buf) < end:
                break
            payloads.append(bytes(self._buf[_HEADER.size:end]))
            del self._buf[:end]
        return payloads

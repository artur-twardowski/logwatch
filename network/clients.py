import socket
import threading as thrd
from network.framing import FrameDecoder, frame


class GenericTCPClient:
    RECV_SIZE = 1024

    def __init__(self, host, port, socket_file=None):
        self._host = host
        self._port = port
        self._socket_file = socket_file
        self._socket = None
        self._receiver_thread = None
        self._enabled = False
        self._connection_loss_cb = None
        self._decoder = FrameDecoder()

    def run(self):
        self._socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        if self._socket_file is not None:
            self._socket = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            target = self._socket_file
        else:
            self._socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            target = (self._host, self._port)

        try:
            self._socket.connect(target)
        except OSError:
            self._socket.close()
            raise

        self._decoder = FrameDecoder()
        self._enabled = True
        self._receiver_thread = thrd.Thread(target=self._receiver_worker)
        self._receiver_thread.start()

    def stop(self):
        self._enabled = False
        if self._receiver_thread is not None:
            self._receiver_thread.join()

    def is_active(self):
        return self._enabled

    def set_connection_loss_cb(self, callback: callable):
        self._connection_loss_cb = callback

    def _receiver_worker(self):
        while self._enabled:
            data_recv = self._socket.recv(self.RECV_SIZE)

            if not data_recv:
                self._enabled = False
                break

            for payload in self._decoder.feed(data_recv):
                self.on_message(payload)

        self._socket.close()

        if self._connection_loss_cb is not None:
            self._connection_loss_cb()

    def send(self, payload: bytes):
        try:
            self._socket.sendall(frame(payload))
        except BrokenPipeError:
            pass

    def on_message(self, payload: bytes):
        pass


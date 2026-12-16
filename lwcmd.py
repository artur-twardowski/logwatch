#!/usr/bin/python3

from sys import argv
from google.protobuf import text_format
from network.clients import GenericTCPClient
from queue import Queue
from utils import pop_args, fatal_error
from protocol import messages


class Configuration:
    def __init__(self):
        self.host = "127.0.0.1"
        self.port = 2207
        self.socket_file = None
        self.commands = []


class TCPClient(GenericTCPClient):
    def __init__(self, config: Configuration):
        super().__init__(config.host, config.port, config.socket_file)
        self._config = config

    def on_message(self, payload):
        pass


def read_args(args):
    arg_queue = Queue()
    config = Configuration()
    for arg in args:
        arg_queue.put(arg)

    while not arg_queue.empty():
        arg = arg_queue.get()

        if arg in ['-F', '--socket-file']:
            socket_file, = pop_args(arg_queue, arg, 'path')
            config.socket_file = socket_file
        elif arg in ['-m', '--marker']:
            marker_name, = pop_args(arg_queue, arg, 'marker-name')
            config.commands.append(messages.set_marker(marker_name))
        elif arg in ['-k', '--kill']:
            config.commands.append(messages.stop_all())
        elif arg in ['-r', '--restart']:
            config.commands.append(messages.restart_all())
        elif arg in ['-i', '--send']:
            endpoint_register, data = pop_args(arg_queue, arg, 'endpoint', 'data')
            config.commands.append(messages.send_stdin(endpoint_register, data))

        elif arg.find(':') != -1:
            host, port = arg.split(':')
            if host != "":
                config.host = host
            if port != "":
                config.port = int(port)
        else:
            fatal_error("Invalid option: \"%s\"" % arg)

    return config


if __name__ == "__main__":
    config = read_args(argv[1:])
    client = TCPClient(config)
    client.run()
    for cmd in config.commands:
        print("Sending: %s" % text_format.MessageToString(cmd, as_one_line=True))
        client.send(cmd.SerializeToString())
    client.stop()

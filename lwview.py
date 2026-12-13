#!/usr/bin/python3

from sys import argv
import json
from network.clients import GenericTCPClient
from time import sleep
from queue import Queue
from utils import pop_args, info, warning, set_log_level, VERSION
from utils import counter_to_int
from utils import TerminalRawMode
from view.formatter import Formatter, resolve_color
from view.configuration import Configuration, Watch
from view.interactive_mode import InteractiveModeContext
from view.console_output import ConsoleOutput
import view.controllers.core as ctl_core
import view.controllers.watches as ctl_watch
import view.controllers.recording as ctl_rec
import view.controllers.triggers as ctl_trig
import view.controllers.endpoint_sending as ctl_ep_send
import view.controllers.endpoint_show_modes as ctl_ep_show
import signal


class TCPClient(GenericTCPClient):
    def __init__(self, config: Configuration, cout: ConsoleOutput):
        super().__init__(config.host, config.port, config.socket_file)
        self._config = config
        self._cout = cout
        self._recv_buffer = bytearray()

    def _handle_keepalive_message(self, data):
        endpoints = {}
        other_actions = {}
        for action_name, action_data in data['actions'].items():
            if action_data['register'] == '-':
                if action_data['state'] != 2:
                    other_actions[action_name] = action_data['state']
            else:
                endpoints[action_data['register']] = (action_name, action_data['state'])
        self._cout.notify_active_actions(endpoints, other_actions)

    def on_data_received(self, recv_data):
        for byte in recv_data:
            if byte == 0:
                data_recv_str = str(self._recv_buffer, 'utf-8')

                if len(data_recv_str) > 0:
                    try:
                        data = json.loads(data_recv_str)
                        if data['type'] == 'data':
                            self._cout.print_line(data);
                        elif data['type'] == 'marker':
                            self._cout.print_marker(data)
                        elif data['type'] == 'keepalive':
                            self._handle_keepalive_message(data)

                    except json.decoder.JSONDecodeError as err:
                        warning("Failed to parse JSON: %s: %s" % (err, data_recv_str))

                self._recv_buffer.clear()
            else:
                self._recv_buffer.append(byte)

    def send_enc(self, data):
        self.send(json.dumps(data))

def read_args(args):
    arg_queue = Queue()
    config = Configuration()
    for arg in args:
        arg_queue.put(arg)

    view_name = "main"
    config_read = False
    socket_file_arg = None

    while not arg_queue.empty():
        arg = arg_queue.get()

        if arg in ['-p', '--port']:
            port_s, = pop_args(arg_queue, arg, "port")
            config.port = int(port_s)
        elif arg in ['-h', '--host']:
            host, = pop_args(arg_queue, arg, "host")
            config.host = host
        elif arg in ['-S', '--socket']:
            port_s, = pop_args(arg_queue, arg, "port")
            config.socket = int(port_s)
        elif arg in ['-F', '--socket-file']:
            socket_file, = pop_args(arg_queue, arg, "path")
            socket_file_arg = socket_file
        elif arg in ['-V', '--view']:
            view_name, = pop_args(arg_queue, arg, "view")
            if config_read:
                warning("Option -V (--view) should be specified before configuration file name")
        elif arg in ['-v', '--verbose']:
            config.log_level += 1
        elif not arg.startswith('-'):
            config.read(arg, view_name)
            config_read = True
        else:
            print("Unknown option: %s" % arg)
            exit(1)

    if socket_file_arg is not None:
        config.socket_file = socket_file_arg
    return config


def pause_callback(console_output, analysis_mode):
    console_output.set_drop_newest_lines_policy(analysis_mode)
    console_output.pause()


def resume_callback(console_output):
    console_output.resume()


def set_watch_callback(interact: InteractiveModeContext,
                       formatter: Formatter,
                       config: Configuration,
                       register: str,
                       params: tuple):
    regex, replacement, background, foreground = params
    watch = Watch()
    watch.set_regex(regex)
    watch.set_replacement(replacement)
    watch.enabled = True
    try:
        watch.format.background_color = {
            "default": resolve_color(background, True)}
    except Exception:
        interact.show_message("Invalid background color specification: %s" % background)
        return False

    try:
        watch.format.foreground_color = {
            "default": resolve_color(foreground, True)}
    except Exception:
        interact.show_message("Invalid foreground color specification: %s" % foreground)
        return False

    if regex == "":
        formatter.delete_watch_style(register)
        config.delete_watch(register)
    else:
        formatter.add_watch_style(register, watch.format)
        config.add_watch(register, watch)

    return True


def set_watch_enable(config: Configuration, registers: str, enabled: bool):
    for register in registers:
        if register in config.watches:
            config.watches[register].enabled = enabled


def send_to_stdin(client: TCPClient, register, data):
    client.send_enc({
        'type': 'send-stdin',
        'endpoint-register': register,
        'data': data
    })


def quit_callback():
    raise KeyboardInterrupt

def disconnect_callback(console_output):
    console_output.print_message("Disconnected from server")

if __name__ == "__main__":
    set_log_level(3)
    info("*** LOGWATCH v%s: lwview" % VERSION)
    config = read_args(argv[1:])
    set_log_level(config.log_level)

    term = TerminalRawMode()
    formatter = Formatter()
    console_output = ConsoleOutput(config, formatter, term)
    interact = InteractiveModeContext(config, formatter, console_output)
    console_output.bind_interact(interact)

    console_output.set_max_held_lines(config.max_held_lines)

    ctl_core.install(
        interact,
        on_quit=lambda: quit_callback(),
        on_set_marker=lambda: client.send_enc({"type": "set-marker"}),
        on_pause=lambda analysis_mode: pause_callback(
            console_output, analysis_mode),
        on_feed=lambda counter: console_output.feed(counter_to_int(counter)))
    ctl_watch.install(
        interact, config,
        on_set_watch=lambda register, params: set_watch_callback(
            interact, formatter, config, register, params),
        on_watch_set_enable=lambda reg, enabled: set_watch_enable(
            config, reg, enabled)
    )
    ctl_ep_send.install(
        interact, config,
        on_send_stdin=lambda register, data: send_to_stdin(
            client, register, data))
    ctl_ep_show.install(interact, config)
    ctl_rec.install(interact)
    ctl_trig.install(interact)

    interact.on_command_buffer_changed(lambda: console_output.notify_status_line_changed())
    interact.on_print_info(lambda fd, content: console_output.print_message(content, fd))

    for endpoint_name, endpoint_style in config.endpoint_styles.items():
        formatter.add_endpoint_style(endpoint_name, endpoint_style)

    for watch_name, watch in config.watches.items():
        formatter.add_watch_style(watch_name, watch.format)
    
    signal.signal(signal.SIGWINCH, lambda s, f: term.request_terminal_size())
    term.set_resize_cb(lambda r, c: console_output.print_message("Terminal resized: %d, %d" % (r, c)))

    term.enter_raw_mode()
    term.request_terminal_size()

    try:
        app_active = True
        client = TCPClient(config, console_output)
        client.set_connection_loss_cb(lambda: disconnect_callback(console_output))

        reconnect_wait_time = 0

        while app_active:
            try:
                if not client.is_active():
                    try:
                        client.run()
                        client.send_enc({'type': 'get-late-join-records'})
                    except (ConnectionRefusedError, FileNotFoundError):
                        sleep(0.01)

                console_output.write_pending_lines()
                console_output.render_status_line()
                interact.read_key(term)
            except KeyboardInterrupt:
                app_active = False

        client.stop()
    except Exception as ex:
        raise
    finally:
        term.exit_raw_mode()
        print("")
        client.stop()


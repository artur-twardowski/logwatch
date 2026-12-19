import threading
from datetime import datetime
from view.formatter import Formatter, Format, repr_endpoint_register


class LogRecorder:
    FILE_NAME_PREFIX = "logwatch-rec-"

    def __init__(self, line_format: Format, formatter: Formatter):
        self._line_format = line_format
        self._formatter = formatter
        self._lock = threading.Lock()
        self._selected = set()
        self._select_all = False
        self._file = None
        self._file_name = None

    def select(self, endpoints):
        self._selected = set(endpoints)
        self._select_all = False

    def select_all(self):
        self._selected = set()
        self._select_all = True

    def is_selected(self, endpoint):
        return self._select_all or endpoint in self._selected

    def has_selection(self):
        return self._select_all or len(self._selected) > 0

    def describe_selection(self):
        if self._select_all:
            return "all endpoints"
        return ", ".join(repr_endpoint_register(ep) for ep in sorted(self._selected))

    def is_recording(self):
        return self._file is not None

    def get_file_name(self):
        return self._file_name

    def start(self):
        """Opens a new recording file in the current working directory and returns its name."""
        with self._lock:
            timestamp = datetime.now().isoformat(timespec='seconds')
            file_name = "%s%s.log" % (self.FILE_NAME_PREFIX, timestamp)
            self._file = open(file_name, 'a', encoding='utf-8', errors='replace')
            self._file_name = file_name
            return file_name

    def stop(self):
        with self._lock:
            if self._file is not None:
                self._file.close()
                self._file = None

    def on_line(self, data):
        """Called on every received data line; writes it if its endpoint is selected."""
        if self._file is None or not self.is_selected(data['endpoint']):
            return

        line_data = dict(data)
        line_data['endpoint-symbol'] = repr_endpoint_register(data['endpoint'])
        line = self._formatter.format_plain_line(self._line_format, line_data)

        with self._lock:
            if self._file is not None:
                self._file.write(line + "\n")
                self._file.flush()

from protocol import logwatch_pb2 as pb


def set_marker(name: str) -> pb.ClientMessage:
    msg = pb.ClientMessage()
    msg.set_marker.name = name
    return msg


def get_late_join_records() -> pb.ClientMessage:
    msg = pb.ClientMessage()
    msg.get_late_join_records.SetInParent()
    return msg


def send_stdin(endpoint_register: str, data: str) -> pb.ClientMessage:
    msg = pb.ClientMessage()
    msg.send_stdin.endpoint_register = endpoint_register
    msg.send_stdin.data = data
    return msg


def stop_all() -> pb.ClientMessage:
    msg = pb.ClientMessage()
    msg.stop_all.SetInParent()
    return msg


def restart_all() -> pb.ClientMessage:
    msg = pb.ClientMessage()
    msg.restart_all.SetInParent()
    return msg


def decode_client_message(payload: bytes) -> pb.ClientMessage:
    msg = pb.ClientMessage()
    msg.ParseFromString(payload)
    return msg


def decode_server_message(payload: bytes):
    """Returns the received record as a dict, or None for an unknown message."""
    msg = pb.ServerMessage()
    msg.ParseFromString(payload)
    kind = msg.WhichOneof('message')

    if kind == 'data':
        rec = msg.data
        return {
            "type": "data",
            "endpoint": rec.endpoint,
            "source": rec.source,
            "fd": rec.fd,
            "data": rec.data,
            "seq": rec.seq,
            "date": rec.date,
            "time": rec.time
        }
    if kind == 'marker':
        rec = msg.marker
        return {
            "type": "marker",
            "name": rec.name,
            "date": rec.date,
            "time": rec.time
        }
    if kind == 'keepalive':
        rec = msg.keepalive
        return {
            "type": "keepalive",
            "seq": rec.seq,
            "actions": {name: {"register": a.register, "state": a.state}
                        for name, a in rec.actions.items()}
        }
    return None

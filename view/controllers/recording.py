from view.interactive_mode import InteractiveModeContext
from view.log_recorder import LogRecorder


def _select_endpoints(ctx: InteractiveModeContext, recorder: LogRecorder, endpoints):
    recorder.select(endpoints)
    ctx.print_info("Selected for recording: %s" % recorder.describe_selection())


def _select_all_endpoints(ctx: InteractiveModeContext, recorder: LogRecorder):
    recorder.select_all()
    ctx.print_info("Selected for recording: %s" % recorder.describe_selection())


def _toggle_recording(ctx: InteractiveModeContext, recorder: LogRecorder):
    if recorder.is_recording():
        file_name = recorder.get_file_name()
        recorder.stop()
        ctx.print_info("Stopped recording to file: %s" % file_name)
        return

    if not recorder.has_selection():
        ctx.show_message("No endpoints selected for recording. Use &<endpoint>r, "
                         "&&<endpoints>;r or &*r to select them first")
        return

    try:
        file_name = recorder.start()
    except OSError as ex:
        ctx.show_message("Cannot open recording file: %s" % ex)
        return

    ctx.print_info("Recording %s to file: %s" % (recorder.describe_selection(), file_name))


def install(ctx: InteractiveModeContext, recorder: LogRecorder):
    ctx.register_action(
        "R",
        "Start/stop recording logs",
        "Starts recording the lines received from the selected endpoints to a "
        "file in the current directory. Press again to stop recording.",
        callback1=lambda _: _toggle_recording(ctx, recorder))

    ctx.register_action(
        "&<Register>r",
        "Select an endpoint for recording",
        "Selects a single endpoint whose lines will be recorded by 'R'.",
        callback2=lambda _, reg: _select_endpoints(ctx, recorder, reg))

    ctx.register_action(
        "&&<Register><Register>*;r",
        "Select multiple endpoints for recording",
        "Selects the endpoints indicated whose lines will be recorded by 'R'.",
        callback4=lambda _1, _2, reg1, regs:
            _select_endpoints(ctx, recorder, reg1 + regs))

    ctx.register_action(
        "&\\*r",
        "Select all endpoints for recording",
        "Selects all endpoints whose lines will be recorded by 'R'.",
        callback2=lambda _1, _2: _select_all_endpoints(ctx, recorder))

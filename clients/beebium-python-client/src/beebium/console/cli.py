# Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
#
# This file is part of Beebium.
#
# Beebium is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. Beebium is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with Beebium.
# If not, see <https://www.gnu.org/licenses/>.

"""The ``beebium-console`` command."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path
from typing import NoReturn

import grpc

from beebium.client.exceptions import BeebiumError
from beebium.console import floppy
from beebium.console.session import DEFAULT_TX_BUFFER, PROMPTS, Console, RunResult

EXIT_OK = 0
EXIT_ERROR = 1
EXIT_TIMEOUT = 2


class _Parser(argparse.ArgumentParser):
    """Reports a usage error as any other error, since argparse's own status is our time-out's."""

    def error(self, message: str) -> NoReturn:
        self.print_usage(sys.stderr)
        self.exit(EXIT_ERROR, f"{self.prog}: {message}\n")


def _parser() -> argparse.ArgumentParser:
    parser = _Parser(
        prog="beebium-console", description="Operate a Beebium machine: type lines at it and read what it prints."
    )
    parser.add_argument(
        "--name", default="default", help="which machine, when there are several (default: %(default)s)"
    )
    commands = parser.add_subparsers(dest="command", required=True)

    launch = commands.add_parser(
        "launch",
        help="start a machine, which runs on until 'stop'",
        epilog="Arguments after -- go to the server, e.g. -- --speed 10.",
    )
    launch.add_argument("--preset", help="preset id or file")
    launch.add_argument("--model", help="machine model (default: the preset's, or model-b)")
    launch.add_argument("--server", type=Path, help="server executable (default: the installed one)")
    launch.add_argument(
        "--tx-buffer",
        type=int,
        default=DEFAULT_TX_BUFFER,
        metavar="N",
        help="bytes of output to hold between commands; the machine waits when it is full (default: %(default)s)",
    )

    attach = commands.add_parser("attach", help="use a running machine that has --rpc-serial")
    attach.add_argument("--port", type=int, required=True)

    run = commands.add_parser(
        "run",
        help="type a line and print what the machine answers",
        epilog=f"Exit status: {EXIT_OK} at the prompt, {EXIT_TIMEOUT} if the time ran out, {EXIT_ERROR} on an error.",
    )
    run.add_argument("line")
    run.add_argument(
        "--prompt",
        help=f"the prompt to wait for, at the end of a line (default: the one on the screen, {' '.join(PROMPTS)})",
    )
    run.add_argument("--until", metavar="TEXT", help="wait until this text is printed, rather than for a prompt")
    run.add_argument("--no-wait", action="store_true", help="type the line and return at once")
    run.add_argument(
        "--timeout", type=float, default=60.0, metavar="SECS", help="emulated seconds (default: %(default)s)"
    )
    run.add_argument("--raw", action="store_true", help="print the bytes as sent, VDU codes included")

    read = commands.add_parser("read", help="print what has arrived, without typing")
    read.add_argument("--prompt", help="the prompt to wait for, at the end of a line (default: any it knows)")
    read.add_argument("--until", metavar="TEXT", help="wait until this text has been printed, rather than a prompt")
    read.add_argument(
        "--timeout",
        type=float,
        metavar="SECS",
        help="emulated seconds to wait (default: none, or 60 with --until)",
    )
    read.add_argument("--raw", action="store_true", help="print the bytes as sent, VDU codes included")

    escape = commands.add_parser("escape", help="press ESCAPE and print what the machine answers")
    break_ = commands.add_parser("break", help="press Break and print what the machine answers")
    break_.add_argument("--ctrl", action="store_true", help="hold CTRL: a hard reset")
    break_.add_argument("--shift", action="store_true", help="hold SHIFT: start the disc's !BOOT")
    for key in (escape, break_):
        key.add_argument("--prompt", help="what to wait for (default: any prompt it knows)")
        key.add_argument(
            "--timeout", type=float, default=60.0, metavar="SECS", help="emulated seconds (default: %(default)s)"
        )
        key.add_argument("--raw", action="store_true", help="print the bytes as sent, VDU codes included")

    commands.add_parser("screen", help="print the text on the screen")
    commands.add_parser("arm", help="copy the machine's output to the serial port again")

    floppy_epilog = (
        "The floppy is the one in drive 0, or the console's own when the drive is empty. "
        "A name starting :2. or ::2. is on its second side."
    )
    put = commands.add_parser("put", help="write files to the floppy in drive 0", epilog=floppy_epilog)
    put.add_argument("host_filepaths", nargs="+", type=Path, metavar="HOSTFILE")
    put.add_argument(
        "--as",
        dest="guest_name",
        metavar="NAME",
        help="name on the floppy: c.hello or, as in Panos, hello-c; ::2.hello-c on the second side",
    )

    rm = commands.add_parser("rm", help="delete files from the floppy in drive 0", epilog=floppy_epilog)
    rm.add_argument("guest_names", nargs="+", metavar="GUESTNAME")

    get = commands.add_parser("get", help="read files from the floppy in drive 0", epilog=floppy_epilog)
    get.add_argument("guest_names", nargs="+", metavar="GUESTNAME")
    get.add_argument("--to", type=Path, required=True, metavar="DIR", dest="host_dirpath")

    commands.add_parser("stop", help="shut the machine down")
    return parser


def _print_result(result: RunResult, raw: bool) -> None:
    if raw:
        sys.stdout.buffer.write(result.data)
        sys.stdout.buffer.flush()
    elif result.text:
        print(result.text, end="" if result.text.endswith("\n") else "\n")


def _timed_out(seconds: float, until: str | None = None) -> int:
    awaited = "no prompt" if until is None else f"{until!r} has not appeared"
    print(
        f"beebium-console: {awaited} after {seconds:g} emulated seconds; 'read --timeout SECS' goes on waiting",
        file=sys.stderr,
    )
    return EXIT_TIMEOUT


def _files_to_put(host_filepaths: list[Path], name: str | None) -> dict[str, bytes]:
    if name is not None and len(host_filepaths) > 1:
        raise floppy.FloppyError("--as names one file")
    return {
        floppy.guest_name(name) if name else floppy.guest_name_for(filepath): filepath.read_bytes()
        for filepath in host_filepaths
    }


def _perform(args: argparse.Namespace, server_args: list[str]) -> int:
    if args.command == "launch":
        console = Console.launch(
            args.name,
            server=args.server,
            model=args.model,
            preset=args.preset,
            tx_buffer=args.tx_buffer,
            server_args=server_args,
        )
    elif args.command == "attach":
        console = Console.attach(args.name, f"localhost:{args.port}")
    else:
        console = Console.open(args.name)
    try:
        match args.command:
            case "launch" | "attach":
                print(console.screen())
                print(
                    f"[{args.name} at {console.record.target}; transcript {console.transcript.filepath}]",
                    file=sys.stderr,
                )
            case "run" | "escape" | "break":
                if args.command == "run":
                    result = console.run(
                        args.line, prompt=args.prompt, until=args.until, wait=not args.no_wait, timeout=args.timeout
                    )
                elif args.command == "escape":
                    result = console.escape(prompt=args.prompt, timeout=args.timeout)
                else:
                    result = console.press_break(
                        ctrl=args.ctrl, shift=args.shift, prompt=args.prompt, timeout=args.timeout
                    )
                _print_result(result, args.raw)
                if not result.at_prompt:
                    return _timed_out(args.timeout, getattr(args, "until", None))
            case "read":
                timeout = args.timeout if args.timeout is not None else 0.0 if args.until is None else 60.0
                result = console.read(prompt=args.prompt, until=args.until, timeout=timeout)
                _print_result(result, args.raw)
                if (timeout > 0 or args.until is not None) and not result.at_prompt:
                    return _timed_out(timeout, args.until)
            case "screen":
                print(console.screen())
            case "arm":
                console.arm()
            case "put":
                files = _files_to_put(args.host_filepaths, args.guest_name)
                console.put(files)
                print("\n".join(files))
            case "rm":
                console.remove([floppy.guest_name(name) for name in args.guest_names])
            case "get":
                contents = console.get([floppy.guest_name(name) for name in args.guest_names])
                args.host_dirpath.mkdir(parents=True, exist_ok=True)
                for name, data in zip(args.guest_names, contents.values(), strict=True):
                    host_filepath = args.host_dirpath / floppy.host_name(name)
                    host_filepath.write_bytes(data)
                    print(host_filepath)
            case "stop":
                console.stop()
    finally:
        console.close()
    return EXIT_OK


def main(argv: list[str] | None = None) -> int:
    argv = list(sys.argv[1:] if argv is None else argv)
    server_args: list[str] = []
    if "--" in argv and "launch" in argv[: argv.index("--")]:
        split = argv.index("--")
        argv, server_args = argv[:split], argv[split + 1 :]
    # Panos's prompt, ->, looks like an option to argparse unless it is joined on.
    for option in ("--prompt", "--until"):
        if option in argv[:-1]:
            at = argv.index(option)
            argv[at : at + 2] = [f"{option}={argv[at + 1]}"]
    args = _parser().parse_args(argv)
    try:
        return _perform(args, server_args)
    except grpc.RpcError as e:
        print(f"beebium-console: the server failed: {e}", file=sys.stderr)
    except (BeebiumError, floppy.FloppyError, OSError) as e:
        print(f"beebium-console: {e}", file=sys.stderr)
    return EXIT_ERROR


if __name__ == "__main__":
    sys.exit(main())

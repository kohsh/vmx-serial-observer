#!/usr/bin/env python3
"""Two-process integration test: server + server_test_client over linked POSIX PTYs.

Creates two raw pseudo-terminals bridged in Python (mimicking a null-modem UART
cable without requiring socat), launches `server --serial <ptyA>` and
`server_test_client --serial <ptyB>`, tests command round-trip, terminates the client,
and relaunches a second client over the same open serial link.
"""

import os
import queue
import re
import select
import subprocess
import sys
import termios
import threading
import time
import tty


def start_reader(stream):
    q = queue.Queue()

    def _run():
        try:
            for line in iter(stream.readline, ""):
                q.put(line.rstrip("\r\n"))
        finally:
            q.put(None)

    t = threading.Thread(target=_run, daemon=True)
    t.start()
    return q


def wait_for_line(q, pattern, timeout=6.0, label="process"):
    regex = re.compile(pattern)
    deadline = time.monotonic() + timeout
    seen = []
    while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise AssertionError(
                f"Timed out waiting for /{pattern}/ from {label}. Seen lines:\n"
                + "\n".join(seen)
            )
        try:
            line = q.get(timeout=min(remaining, 0.2))
        except queue.Empty:
            continue
        if line is None:
            raise AssertionError(
                f"{label} EOF before matching /{pattern}/. Seen lines:\n"
                + "\n".join(seen)
            )
        seen.append(line)
        m = regex.search(line)
        if m:
            return line, m


def main():
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <server_bin> <test_client_bin>", file=sys.stderr)
        return 2

    server_bin, client_bin = sys.argv[1], sys.argv[2]

    m_a, s_a = os.openpty()
    m_b, s_b = os.openpty()
    for fd in (m_a, s_a, m_b, s_b):
        tty.setraw(fd, termios.TCSANOW)

    pty_a = os.ttyname(s_a)
    pty_b = os.ttyname(s_b)

    stop_bridge = threading.Event()

    def bridge_loop():
        while not stop_bridge.is_set():
            try:
                rlist, _, _ = select.select([m_a, m_b], [], [], 0.05)
            except OSError:
                break
            for fd in rlist:
                try:
                    data = os.read(fd, 1024)
                    if not data:
                        continue
                    dst = m_b if fd == m_a else m_a
                    os.write(dst, data)
                except OSError:
                    pass

    bridge_thread = threading.Thread(target=bridge_loop, daemon=True)
    bridge_thread.start()

    server = subprocess.Popen(
        [
            server_bin,
            "--mock-mixer",
            "--serial",
            pty_a,
            "--baud",
            "115200",
            "--peakSamplingPeriod",
            "50",
            "--heartbeatTimeout",
            "3000",
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        bufsize=1,
    )
    server_out = start_reader(server.stdout)

    try:
        wait_for_line(server_out, r"LISTENING serial://", timeout=20.0, label="server")

        # Client 1 connects over virtual serial PTY
        c1 = subprocess.Popen(
            [
                client_bin,
                "--headless",
                "--serial",
                pty_b,
                "--baud",
                "115200",
                "--peakSamplingPeriod",
                "50",
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        c1_out = start_reader(c1.stdout)
        try:
            wait_for_line(
                c1_out,
                r"EVENT SNAPSHOT_COMPLETE epoch=1 devices=2 sessions=2",
                timeout=15.0,
                label="serial_client1",
            )
            c1.stdin.write("set-dev-vol 1 0.5\n")
            c1.stdin.flush()
            wait_for_line(
                c1_out,
                r"EVENT PROTOCOL RX ACK .*msg=SET_DEVICE_VOLUME status=OK",
                timeout=3.0,
                label="serial_client1",
            )
            c1.stdin.write("quit\n")
            c1.stdin.flush()
            assert c1.wait(timeout=3.0) == 0
        finally:
            if c1.poll() is None:
                c1.kill()
                c1.wait()

        # Client 2 relaunches on the same open UART link (unsolicited CLIENT_HELLO -> epoch=2)
        c2 = subprocess.Popen(
            [
                client_bin,
                "--headless",
                "--serial",
                pty_b,
                "--baud",
                "115200",
                "--peakSamplingPeriod",
                "50",
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        c2_out = start_reader(c2.stdout)
        try:
            wait_for_line(
                c2_out,
                r"EVENT SNAPSHOT_COMPLETE epoch=2 devices=2 sessions=2",
                timeout=15.0,
                label="serial_client2",
            )
            c2.stdin.write("quit\n")
            c2.stdin.flush()
            assert c2.wait(timeout=3.0) == 0
        finally:
            if c2.poll() is None:
                c2.kill()
                c2.wait()

        print("Two-process serial PTY integration test passed.")
        return 0
    finally:
        server.terminate()
        try:
            server.wait(timeout=3.0)
        except subprocess.TimeoutExpired:
            server.kill()
            server.wait()
        stop_bridge.set()
        bridge_thread.join(timeout=1.0)
        for fd in (m_a, s_a, m_b, s_b):
            try:
                os.close(fd)
            except OSError:
                pass


if __name__ == "__main__":
    sys.exit(main())

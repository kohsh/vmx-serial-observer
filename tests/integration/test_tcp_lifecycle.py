#!/usr/bin/env python3
"""Two-process integration test: server + server_test_client over localhost TCP.

Verifies:
  1. Server starts with --mock-mixer --tcp 0 and prints its bound endpoint.
  2. Client #1 connects, completes handshake + snapshot (epoch=1), mutates device
     volume (ACK + DEVICE_UPDATED), performs unsolicited rehello (epoch=2), and quits cleanly.
  3. Client #2 connects to the SAME running server (epoch=3), observes persisted volume,
     and is abruptly killed (SIGKILL / terminate) to simulate crash/unplug.
  4. Client #3 connects to the SAME running server (epoch=4) and receives a fresh snapshot.
"""

import queue
import re
import subprocess
import sys
import threading
import time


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


def wait_for_line(q, pattern, timeout=5.0, label="process"):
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


def wait_for_all(q, patterns, timeout=5.0, label="process"):
    remaining_pats = [re.compile(p) for p in patterns]
    deadline = time.monotonic() + timeout
    seen = []
    while remaining_pats:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            missing = [p.pattern for p in remaining_pats]
            raise AssertionError(
                f"Timed out waiting for {missing} from {label}. Seen lines:\n"
                + "\n".join(seen)
            )
        try:
            line = q.get(timeout=min(remaining, 0.2))
        except queue.Empty:
            continue
        if line is None:
            missing = [p.pattern for p in remaining_pats]
            raise AssertionError(
                f"{label} EOF before matching {missing}. Seen lines:\n"
                + "\n".join(seen)
            )
        seen.append(line)
        remaining_pats = [p for p in remaining_pats if not p.search(line)]


def main():
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <server_bin> <test_client_bin>", file=sys.stderr)
        return 2

    server_bin, client_bin = sys.argv[1], sys.argv[2]

    server = subprocess.Popen(
        [
            server_bin,
            "--mock-mixer",
            "--tcp",
            "0",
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
    server_err = start_reader(server.stderr)

    try:
        _, m = wait_for_line(
            server_out, r"LISTENING tcp://([^:\s]+):(\d+)", timeout=20.0, label="server"
        )
        host, port = m.group(1), m.group(2)
        endpoint = f"{host}:{port}"

        # --- Client 1: connect, mutate volume, rehello, clean quit ---
        c1 = subprocess.Popen(
            [
                client_bin,
                "--headless",
                "--tcp",
                endpoint,
                "--peakSamplingPeriod",
                "50",
                "--no-reconnect",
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
                label="client1",
            )

            c1.stdin.write("list\n")
            c1.stdin.flush()
            _, dev_match = wait_for_line(
                c1_out,
                r'DEVICE handle=(\d+) name="Mock Speakers"',
                timeout=3.0,
                label="client1",
            )
            dev_handle = dev_match.group(1)

            c1.stdin.write(f"set-dev-vol {dev_handle} 0.25\n")
            c1.stdin.flush()
            wait_for_all(
                c1_out,
                [
                    r"EVENT PROTOCOL RX ACK .*msg=SET_DEVICE_VOLUME status=OK",
                    rf"EVENT PROTOCOL RX DEVICE_UPDATED #{dev_handle} vol=25\.0%",
                ],
                timeout=3.0,
                label="client1",
            )

            c1.stdin.write("ping\n")
            c1.stdin.flush()

            c1.stdin.write("set-peak 100\n")
            c1.stdin.flush()
            wait_for_line(
                c1_out,
                r"EVENT PROTOCOL RX ACK .*msg=SET_PEAK_PERIOD status=OK",
                timeout=3.0,
                label="client1",
            )

            c1.stdin.write("resync\n")
            c1.stdin.flush()
            wait_for_line(
                c1_out,
                r"EVENT SNAPSHOT_COMPLETE epoch=1 devices=2 sessions=2",
                timeout=3.0,
                label="client1",
            )

            c1.stdin.write("stats\n")
            c1.stdin.flush()
            wait_for_line(
                c1_out,
                r"STATS state=CONNECTED epoch=1 .*rtt_ms=\d+",
                timeout=3.0,
                label="client1",
            )

            # Unsolicited re-handshake (simulated MCU reboot)
            c1.stdin.write("rehello\n")
            c1.stdin.flush()
            wait_for_line(
                c1_out,
                r"EVENT SNAPSHOT_COMPLETE epoch=2 devices=2 sessions=2",
                timeout=3.0,
                label="client1",
            )

            c1.stdin.write("quit\n")
            c1.stdin.flush()
            assert c1.wait(timeout=3.0) == 0, f"client1 exited with {c1.returncode}"
        finally:
            if c1.poll() is None:
                c1.kill()
                c1.wait()

        # Verify server saw disconnect cleanly
        wait_for_line(server_err, r"Client session closed", timeout=3.0, label="server_stderr")

        # --- Client 2: reconnect, verify persisted state, then abrupt kill ---
        c2 = subprocess.Popen(
            [
                client_bin,
                "--headless",
                "--tcp",
                endpoint,
                "--peakSamplingPeriod",
                "50",
                "--no-reconnect",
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
                r"EVENT SNAPSHOT_COMPLETE epoch=3 devices=2 sessions=2",
                timeout=15.0,
                label="client2",
            )
            c2.stdin.write("list\n")
            c2.stdin.flush()
            wait_for_line(
                c2_out,
                rf'DEVICE handle={dev_handle} name="Mock Speakers".*vol=0\.2500',
                timeout=3.0,
                label="client2",
            )
        finally:
            # Abruptly kill client2 to simulate process crash / unplug
            c2.kill()
            c2.wait(timeout=3.0)

        wait_for_line(server_err, r"Client session closed", timeout=3.0, label="server_stderr")

        # --- Client 3: verify server recovered and serves fresh snapshot (epoch=4) ---
        c3 = subprocess.Popen(
            [
                client_bin,
                "--headless",
                "--tcp",
                endpoint,
                "--peakSamplingPeriod",
                "50",
                "--no-reconnect",
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        c3_out = start_reader(c3.stdout)
        try:
            wait_for_line(
                c3_out,
                r"EVENT SNAPSHOT_COMPLETE epoch=4 devices=2 sessions=2",
                timeout=15.0,
                label="client3",
            )
            c3.stdin.write("quit\n")
            c3.stdin.flush()
            assert c3.wait(timeout=3.0) == 0, f"client3 exited with {c3.returncode}"
        finally:
            if c3.poll() is None:
                c3.kill()
                c3.wait()

        assert server.poll() is None, "server exited unexpectedly while clients came and went"
        print("Two-process TCP lifecycle integration test passed.")
        return 0
    finally:
        server.terminate()
        try:
            server.wait(timeout=3.0)
        except subprocess.TimeoutExpired:
            server.kill()
            server.wait()


if __name__ == "__main__":
    sys.exit(main())

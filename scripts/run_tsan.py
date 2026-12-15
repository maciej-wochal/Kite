#!/usr/bin/env python3
import ctypes
import os
import subprocess
import sys

ADDR_NO_RANDOMIZE = 0x0040000


def main() -> int:
    if sys.platform.startswith("linux"):
        try:
            libc = ctypes.CDLL(None)
            libc.personality(ADDR_NO_RANDOMIZE)
        except Exception as exc:
            print(f"[run_tsan] Warning: could not set ADDR_NO_RANDOMIZE: {exc}", file=sys.stderr)

    cmd = sys.argv[1:] if len(sys.argv) > 1 else [
        "ctest",
        "--test-dir",
        "build-tsan",
        "--output-on-failure",
        "-R",
        "^(ThreadTests|TimerTests|ProcessTests|HttpServerTests|WebSocketTests|SchedulerTests|SqlTests|FileSystemWatcherTests|SharedMemoryTests|LocalSocketTests|SslSocketTests|StressAndPerfTests)$",
    ]
    return subprocess.call(cmd, env=os.environ.copy())


if __name__ == "__main__":
    raise SystemExit(main())

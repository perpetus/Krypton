# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Run Ninja until it finishes or a deadline passes, and keep its errors."""

from dataclasses import dataclass, field
import os
import queue
import re
import signal
import subprocess
import threading
import time

_STATUS = re.compile(r'^\[(\d+)/(\d+)\] ')
_REPORT_EVERY = 60  # seconds between progress lines in the log
_GRACE = 10 * 60  # Ninja waits for the commands it started.
_RECORD = 'ninja.pid'  # beside the log, while Ninja runs


@dataclass
class Result:
    status: str  # 'finished', 'paused' or 'failed'
    failures: list = field(default_factory=list)


def _start(command, cwd, env):
    # Windows delivers a break to a process group, so Ninja needs its own.
    flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == 'nt' else 0
    return subprocess.Popen(command, cwd=cwd, env=env, creationflags=flags,
                            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, encoding='utf-8',
                            errors='replace')


def _interrupt(process):
    """Ask Ninja to stop: it ends its commands and removes half-written files."""
    print('The time for this stage is up; stopping Ninja.', flush=True)
    process.send_signal(signal.CTRL_BREAK_EVENT if os.name == 'nt' else signal.SIGINT)


def _kill(pid):
    if os.name == 'nt':
        subprocess.run(['taskkill', '/T', '/F', '/PID', str(pid)], check=False)
    else:
        os.kill(pid, signal.SIGKILL)


def stop_leftover(folder):
    """End a Ninja that a cancelled step left running, so its files stop changing.

    What it was making counts as unfinished: it has no entry in Ninja's logs.
    """
    record = folder / _RECORD
    if not record.is_file():
        return
    pid = int(record.read_text(encoding='utf-8'))
    record.unlink()
    print(f'Stopping the Ninja that a cancelled step left running ({pid})', flush=True)
    if os.name == 'nt':
        _kill(pid)
        return
    try:
        os.kill(pid, signal.SIGINT)
        for _ in range(60):
            time.sleep(1)
            os.kill(pid, 0)
        _kill(pid)
    except ProcessLookupError:
        pass  # It ended.


def run(command, cwd, env, deadline, log):
    """Run command, echoing everything but routine progress."""
    process = _start(command, cwd, env)
    record = log.with_name(_RECORD)
    record.write_text(str(process.pid), encoding='utf-8')
    lines = queue.Queue()

    def read():
        for line in process.stdout:
            lines.put(line)
        lines.put(None)

    threading.Thread(target=read, daemon=True).start()
    failures, failure = [], None
    reported = 0.0
    stopping = None
    with log.open('a', encoding='utf-8') as copy:
        while True:
            now = time.time()
            if stopping is None and now >= deadline:
                stopping = now
                _interrupt(process)
            elif stopping and now >= stopping + _GRACE:
                _kill(process.pid)
                break
            try:
                line = lines.get(timeout=5)
            except queue.Empty:
                continue
            if line is None:
                break
            copy.write(line)
            if _STATUS.match(line):
                failure = None
                if now - reported < _REPORT_EVERY:
                    continue
                reported = now
            elif line.startswith('FAILED: '):
                failure = [line.rstrip()]
                # Stopping Ninja makes the commands it ends look failed.
                if stopping is None:
                    failures.append(failure)
            elif failure is not None and len(failure) < 60:
                failure.append(line.rstrip())
            print(line, end='', flush=True)
    code = process.wait()
    record.unlink(missing_ok=True)
    if failures:
        return Result('failed', failures)
    if stopping is not None:
        return Result('paused')
    return Result('finished' if code == 0 else 'failed')

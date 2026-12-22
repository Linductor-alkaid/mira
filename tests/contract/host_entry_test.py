"""A killed terminal must leave a recoverable receipt, never a second reply."""

import os
import re
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile


env = {k: v for k, v in os.environ.items() if not k.startswith('MIRA_MEMORY_')}
env['MIRA_MEMORY_AGENT_ID'] = '0123456789abcdef0123456789abcdef'
with tempfile.TemporaryDirectory() as root:
    command = [sys.argv[1], root, '--message-ids']
    with subprocess.Popen(command, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, text=True) as first:
        try:
            first.stdin.write('id\thello\n')
            first.stdin.flush()
            if 'Restricted intake only' not in first.stderr.readline():
                raise SystemExit('missing restricted intake notice')
            receipt = first.stderr.readline()
            if not re.fullmatch(r'accepted: [0-9a-f]{32}\n', receipt):
                raise SystemExit(f'invalid receipt: {receipt!r}')
            # Another process cannot open the same directory before recovery.
            blocked = subprocess.run(command, env=env, input='id\thello\n', text=True,
                                     capture_output=True, timeout=10)
            if blocked.returncode != 1 or 'accepted:' in blocked.stderr:
                raise SystemExit(f'unexpected concurrent open: {blocked!r}')
        finally:
            first.kill()
            first.wait(timeout=10)
        if first.stdout.read():
            raise SystemExit('intake unexpectedly produced a reply')

    for flags, message, expected, diagnostic in [
        (['--message-ids'], 'id\thello\n', 0, receipt + 'pending inputs: 1'),
        (['--message-ids'], 'id\tchanged\n', 1, 'input rejected\npending inputs: 1'),
        ([], 'other\n', 0, 'pending inputs: 2'),
        (['--inspect-file'], '', 2, 'Usage:'),
    ]:
        result = subprocess.run([sys.argv[1], root, *flags], env=env, input=message,
                                text=True, capture_output=True, timeout=10)
        if result.returncode != expected or diagnostic not in result.stderr or result.stdout:
            raise SystemExit(f'unexpected terminal behavior {flags}: {result!r}')

    # Break only the private original after shutdown. Neither an intact ID nor a
    # caller supplying the missing text is enough to issue another receipt.
    connection = sqlite3.connect(Path(root) / 'intake.db')
    with connection:
        connection.execute("UPDATE intake SET original = ''")
    connection.close()
    damaged = subprocess.run(command, env=env, input='id\thello\n', text=True,
                             capture_output=True, timeout=10)
    if damaged.returncode != 1 or 'binding is damaged' not in damaged.stderr:
        raise SystemExit(f'unexpected damaged intake behavior: {damaged!r}')

"""Provider handoff survives process loss; a new input still makes progress."""

import json
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory() as root:
    def run(mode):
        return subprocess.run([sys.argv[1], mode, root], timeout=10, capture_output=True, text=True)

    lost = run('crash')
    if lost.returncode != 42 or not re.fullmatch(r'[0-9a-f]{32}\n', lost.stdout):
        raise SystemExit(f'provider never took the operation: {lost!r}')
    recovered = run('recover')
    if recovered.returncode != 0 or recovered.stdout != lost.stdout:
        raise SystemExit(f'recovery lost the original operation: {recovered!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        interrupted, completed = db.execute(
            'SELECT phase, operation, draft, usage FROM intake ORDER BY sequence').fetchall()
        if interrupted != ('Reasoning', lost.stdout.strip(), '', ''):
            raise SystemExit('recovery rewrote an uncertain model operation')
        if (completed[0] != 'Verifying' or completed[2] != 'private draft' or
                json.loads(completed[3])['output'] != '5'):
            raise SystemExit('missing private draft or usage evidence')
        db.execute("UPDATE store_meta SET value = '1.0' WHERE key = 'schema_version'")
    db.close()
    old = run('recover')
    if old.returncode != 1 or 'check failed: service' not in old.stderr:
        raise SystemExit(f'old schema accepted: {old!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        if db.execute("SELECT value FROM store_meta WHERE key = 'schema_version'").fetchone() != ('1.0',):
            raise SystemExit('old schema version was overwritten')
        db.execute("UPDATE store_meta SET value = '2.0' WHERE key = 'schema_version'")
        db.execute("UPDATE intake SET phase = 'Idle', operation = '' WHERE phase = 'Reasoning'")
    db.close()
    damaged = run('recover')
    if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
        raise SystemExit(f'corrupt dispatch binding accepted: {damaged!r}')

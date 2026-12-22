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
        if interrupted[:3] != ('Reasoning', lost.stdout.strip(), ''):
            raise SystemExit('recovery rewrote an uncertain model operation')
        pending, settled = json.loads(interrupted[3]), json.loads(completed[3])
        if (pending['status'] != 'pending' or pending['request'] != lost.stderr.strip() or
                pending['output'] is not None or pending['request'] == settled['request']):
            raise SystemExit('lost or reused actual provider attempt')
        for entry in (pending, settled):
            if (not entry['profile_digest'] or entry['reserved_requests'] != '1' or
                    int(entry['reserved_input']) <= 0 or int(entry['reserved_output']) <= 0 or
                    entry['cost_micros'] is not None or entry['reserved_cost_micros'] is not None):
                raise SystemExit('lost source, reservation or unknown price')
        if (completed[0] != 'Verifying' or completed[2] != 'private draft' or
                settled['status'] != 'responded' or settled['output'] != '5'):
            raise SystemExit('missing private draft or usage evidence')
        db.execute("UPDATE store_meta SET value = '2.0' WHERE key = 'schema_version'")
    db.close()
    old = run('recover')
    if old.returncode != 1 or 'check failed: service' not in old.stderr:
        raise SystemExit(f'old schema accepted: {old!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        if db.execute("SELECT value FROM store_meta WHERE key = 'schema_version'").fetchone() != ('2.0',):
            raise SystemExit('old schema version was overwritten')
        db.execute("UPDATE store_meta SET value = '3.0' WHERE key = 'schema_version'")
        db.execute("UPDATE intake SET usage = ? WHERE phase = 'Reasoning'", (completed[3],))
    db.close()
    damaged = run('recover')
    if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
        raise SystemExit(f'swapped accounting binding accepted: {damaged!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        db.execute("UPDATE intake SET usage = ? WHERE phase = 'Reasoning'", (interrupted[3],))
        db.execute("UPDATE intake SET phase = 'Idle', operation = '' WHERE phase = 'Reasoning'")
    db.close()
    damaged = run('recover')
    if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
        raise SystemExit(f'corrupt dispatch binding accepted: {damaged!r}')

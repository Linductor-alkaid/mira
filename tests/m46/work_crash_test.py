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
        db.execute("UPDATE store_meta SET value = '3.0' WHERE key = 'schema_version'")
    db.close()
    old = run('recover')
    if old.returncode != 1 or 'check failed: service' not in old.stderr:
        raise SystemExit(f'old schema accepted: {old!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        if db.execute("SELECT value FROM store_meta WHERE key = 'schema_version'").fetchone() != ('3.0',):
            raise SystemExit('old schema version was overwritten')
        db.execute("UPDATE store_meta SET value = '4.0' WHERE key = 'schema_version'")
        db.execute("UPDATE intake SET usage = ? WHERE phase = 'Reasoning'", (completed[3],))
    db.close()
    damaged = run('recover')
    if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
        raise SystemExit(f'swapped accounting binding accepted: {damaged!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        db.execute("UPDATE intake SET usage = ? WHERE phase = 'Reasoning'", (interrupted[3],))
    db.close()
    proof = run('settle')
    if proof.returncode != 0 or proof.stdout != lost.stdout or proof.stderr != lost.stderr:
        raise SystemExit(f'lookup did not bind the original operation and attempt: {proof!r}')
    again = run('settled')
    if again.returncode != 0:
        raise SystemExit(f'settled attempt queried or inferred twice: {again!r}')
    for field, replacement in [('scope', '0' * 64), ('sequence', 10)]:
        db = sqlite3.connect(Path(root) / 'intake.db')
        with db:
            original, = db.execute(f"SELECT {field} FROM intake WHERE phase = 'Failed'").fetchone()
            db.execute(f"UPDATE intake SET {field} = ? WHERE phase = 'Failed'", (replacement,))
        db.close()
        damaged = run('settled')
        if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
            raise SystemExit(f'corrupt {field} binding accepted: {damaged!r}')
        db = sqlite3.connect(Path(root) / 'intake.db')
        with db:
            db.execute(f"UPDATE intake SET {field} = ? WHERE phase = 'Failed'", (original,))
        db.close()
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        resolved, other = db.execute(
            'SELECT phase, operation, draft, usage FROM intake ORDER BY sequence').fetchall()
        if resolved[:3] != ('Failed', lost.stdout.strip(), '') or other != completed:
            raise SystemExit('late evidence revived a draft or changed unrelated work')
        record = json.loads(resolved[3])
        if (record['status'] != 'responded' or record['input'] != '3' or record['output'] != '7'
                or not record['resolved_digest'] or 'fixture-private-model' in resolved[3]
                or any(record[key] != pending[key] for key in ('profile_digest', 'request',
                    'reserved_input', 'reserved_output', 'reserved_requests',
                    'reserved_cost_micros', 'cost_micros'))):
            raise SystemExit('reconciliation lost reservation or model evidence')
        db.execute("UPDATE intake SET phase = 'Idle', operation = '' WHERE phase = 'Failed'")
    db.close()
    damaged = run('recover')
    if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
        raise SystemExit(f'corrupt dispatch binding accepted: {damaged!r}')

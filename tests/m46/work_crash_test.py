"""Model and platform handoffs survive process loss without reissuing work."""

import json
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
import tempfile


def run(root, mode):
    return subprocess.run([sys.argv[1], mode, root], timeout=10, capture_output=True, text=True)


# The resident worker reads accepted work directly. Refuse its first durable
# reservation, then restart with no receive() and no outstanding model call.
with tempfile.TemporaryDirectory() as root:
    if run(root, 'init').returncode:
        raise SystemExit('cannot prepare model reservation fault')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        db.execute("CREATE TRIGGER block_model BEFORE UPDATE OF phase ON intake "
                   "WHEN NEW.phase='Reasoning' BEGIN SELECT RAISE(ABORT,'blocked'); END")
    db.close()
    rejected = run(root, 'reject-reservation')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        rows = db.execute('SELECT acceptance, work, phase, operation, usage FROM intake').fetchall()
        if (rejected.returncode or len(rows) != 1 or rows[0][0] != rejected.stdout.strip() or
                rows[0][2:] != ('Idle', '', '')):
            raise SystemExit(f'reservation failure lost intake or started a model: {rejected!r}')
        db.execute('DROP TRIGGER block_model')
    db.close()
    resumed = run(root, 'resume')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        if (resumed.returncode or resumed.stdout.strip() != rows[0][1] or
                db.execute('SELECT acceptance, work, phase FROM intake').fetchall() !=
                [(*rows[0][:2], 'Completed')]):
            raise SystemExit(f'restart did not finish the original work: {resumed!r}')
    db.close()


with tempfile.TemporaryDirectory() as root:
    lost = run(root, 'crash')
    if lost.returncode != 42 or not re.fullmatch(r'[0-9a-f]{32}\n', lost.stdout):
        raise SystemExit(f'provider never took the operation: {lost!r}')
    recovered = run(root, 'recover')
    if recovered.returncode != 0 or recovered.stdout != lost.stdout:
        raise SystemExit(f'recovery lost the original operation: {recovered!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        interrupted, completed = db.execute(
            'SELECT phase, operation, outbound, usage FROM intake ORDER BY sequence').fetchall()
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
        if (completed[0] != 'Completed' or completed[2] or
                settled['status'] != 'responded' or settled['output'] != '5'):
            raise SystemExit('unexpected outbound message or missing usage evidence')
        db.execute("UPDATE store_meta SET value = '10.0' WHERE key = 'schema_version'")
    db.close()
    old = run(root, 'recover')
    if old.returncode != 1 or 'check failed: service' not in old.stderr:
        raise SystemExit(f'old schema accepted: {old!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        if db.execute("SELECT value FROM store_meta WHERE key = 'schema_version'").fetchone() != ('10.0',):
            raise SystemExit('old schema version was overwritten')
        db.execute("UPDATE store_meta SET value = '11.0' WHERE key = 'schema_version'")
        db.execute("UPDATE intake SET usage = ? WHERE phase = 'Reasoning'", (completed[3],))
    db.close()
    damaged = run(root, 'recover')
    if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
        raise SystemExit(f'swapped accounting binding accepted: {damaged!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        db.execute("UPDATE intake SET usage = ? WHERE phase = 'Reasoning'", (interrupted[3],))
    db.close()
    proof = run(root, 'settle')
    if proof.returncode != 0 or proof.stdout != lost.stdout or proof.stderr != lost.stderr:
        raise SystemExit(f'lookup did not bind the original operation and attempt: {proof!r}')
    again = run(root, 'settled')
    if again.returncode != 0:
        raise SystemExit(f'settled attempt queried or inferred twice: {again!r}')
    for field, replacement in [('scope', '0' * 64), ('sequence', 10)]:
        db = sqlite3.connect(Path(root) / 'intake.db')
        with db:
            original, = db.execute(f"SELECT {field} FROM intake WHERE phase = 'Failed'").fetchone()
            db.execute(f"UPDATE intake SET {field} = ? WHERE phase = 'Failed'", (replacement,))
        db.close()
        damaged = run(root, 'settled')
        if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
            raise SystemExit(f'corrupt {field} binding accepted: {damaged!r}')
        db = sqlite3.connect(Path(root) / 'intake.db')
        with db:
            db.execute(f"UPDATE intake SET {field} = ? WHERE phase = 'Failed'", (original,))
        db.close()
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        resolved, other = db.execute(
            'SELECT phase, operation, outbound, usage FROM intake ORDER BY sequence').fetchall()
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
    damaged = run(root, 'recover')
    if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
        raise SystemExit(f'corrupt dispatch binding accepted: {damaged!r}')


# Each run starts a fresh service. Keep the same input ID through the crash,
# redelivery, and lookup. Only the unfinished *model* operation is queryable.
for mode, code in [('crash-command', 43), ('crash-feedback', 45), ('command-ok', 0)]:
    with tempfile.TemporaryDirectory() as root:
        result = run(root, mode)
        if result.returncode != code:
            raise SystemExit(f'{mode} did not reach the expected handoff: {result!r}')
        db = sqlite3.connect(Path(root) / 'intake.db')
        phase, op, outbound, usage, prior = db.execute(
            'SELECT phase, operation, outbound, usage, prior FROM intake').fetchone()
        db.close()
        if 'fixture-private' in prior + usage:
            raise SystemExit('command inputs or outputs leaked into evidence')
        records = [json.loads(line) for line in prior.splitlines()]
        records.append({'operation': op, 'evidence': json.loads(usage)})
        if len({r['operation'] for r in records}) != len(records):
            raise SystemExit('operation id was reused')
        first, command, *follow = [r['evidence'] for r in records]
        if (first['status'] != 'responded' or first['output'] != '5' or
                command['tool'] != 'exec' or not command['arguments_digest']):
            raise SystemExit('lost original reservation or command binding')
        if mode == 'crash-command':
            if (follow or command['status'] != 'pending' or phase != 'Acting' or outbound or
                    op != result.stdout.strip()):
                raise SystemExit('invalid interrupted command')
            for _ in range(2):
                pending = run(root, 'command-pending')
                if pending.returncode or pending.stdout != result.stdout:
                    raise SystemExit(f'reissued or lost a command: {pending!r}')
            continue
        last, = follow
        if (command['status'] != 'exited' or command['exit_code'] != 7 or
                not command['output_digest'] or last['request'] == first['request'] or
                last['profile_digest'] != first['profile_digest'] or
                last['reserved_requests'] != '1' or int(last['reserved_input']) <= 0):
            raise SystemExit('missing command receipt or independent feedback reservation')
        if mode == 'crash-feedback':
            if (phase != 'Reasoning' or outbound or op != result.stdout.strip() or
                    last['status'] != 'pending' or result.stderr.strip() != last['request']):
                raise SystemExit('wrong pending feedback attempt')
            proof = run(root, 'settle')
            if proof.returncode or proof.stdout != result.stdout or proof.stderr != result.stderr:
                raise SystemExit(f'wrong operation reconciled: {proof!r}')
            db = sqlite3.connect(Path(root) / 'intake.db')
            updated, evidence = db.execute('SELECT prior, usage FROM intake').fetchone()
            db.close()
            if updated != prior or json.loads(evidence)['output'] != '7':
                raise SystemExit('reconciliation overwrote earlier accounting')
        elif (phase != 'Completed' or outbound or
              last['status'] != 'responded' or last['output'] != '8'):
            raise SystemExit('lost final response or usage')
        db = sqlite3.connect(Path(root) / 'intake.db')
        with db:
            db.execute("UPDATE intake SET prior = ''")
        db.close()
        damaged = run(root, 'settled')
        if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
            raise SystemExit(f'discarded prior operations accepted: {damaged!r}')


def files(root, mode):
    return subprocess.run([sys.argv[2], mode, root], timeout=10, capture_output=True, text=True)


# A read interrupted after take has no effect to reconcile. A conditional
# commit interrupted after the simulated change must never be issued again.
for mode, code in [('read', 46), ('commit', 47), ('ok', 0)]:
    with tempfile.TemporaryDirectory() as root:
        result = files(root, mode)
        if result.returncode != code:
            raise SystemExit(f'{mode} did not reach the file handoff: {result!r}')
        db = sqlite3.connect(Path(root) / 'intake.db')
        phase, op, outbound, usage, prior = db.execute(
            'SELECT phase, operation, outbound, usage, prior FROM intake').fetchone()
        db.close()
        if any(s in usage + prior for s in ('private-path', 'private-object', 'private-new', 'abcdef')):
            raise SystemExit('file data leaked into operation evidence')
        records = [json.loads(line) for line in prior.splitlines()]
        records.append({'operation': op, 'evidence': json.loads(usage)})
        if len({r['operation'] for r in records}) != len(records):
            raise SystemExit('file operation id was reused')
        initial, read, *rest = [r['evidence'] for r in records]
        if (initial['status'] != 'responded' or read['tool'] != 'read' or
                read['phase'] != 'snapshot' or not read['arguments_digest']):
            raise SystemExit('missing initial model or read evidence')
        if mode == 'read':
            if phase != 'Observing' or outbound or rest or read['status'] != 'pending':
                raise SystemExit('invalid interrupted snapshot')
            for _ in range(2):
                failed = files(root, 'failed')
                if failed.returncode:
                    raise SystemExit(f'reissued read or unresolved effect: {failed!r}')
            continue
        feedback, check, commit, *tail = rest
        if (read['status'] != 'observed' or feedback['status'] != 'responded' or
                check['tool'] != 'write' or check['phase'] != 'snapshot' or
                check['status'] != 'observed' or check['proposal'] != records[4]['operation'] or
                check['revision_digest'] != commit['expected_digest'] or
                commit['phase'] != 'commit' or not commit['content_digest']):
            raise SystemExit('conditional commit was not bound to its own preflight')
        if mode == 'commit':
            if phase != 'Acting' or outbound or tail or commit['status'] != 'pending':
                raise SystemExit('invalid interrupted commit')
            for _ in range(2):
                pending = files(root, 'pending')
                if pending.returncode or pending.stdout.strip() != op:
                    raise SystemExit(f'reissued or lost a commit: {pending!r}')
            continue
        last, = tail
        if (phase != 'Completed' or outbound or commit['status'] != 'committed' or
                commit['revision_digest'] == commit['expected_digest'] or
                last['status'] != 'responded' or
                len({r['request'] for r in (initial, feedback, last)}) != 3):
            raise SystemExit('lost the committed revision or independent feedback')


def relations(root, mode):
    return subprocess.run([sys.argv[3], mode, root], timeout=10, capture_output=True, text=True)


# Crash after the provider takes a comparison, decision or draft request.
for mode, code in [('compare', 50), ('draft', 51), ('decide', 52), ('reply', 53)]:
    with tempfile.TemporaryDirectory() as root:
        lost = relations(root, mode)
        if lost.returncode != code:
            raise SystemExit(f'wrong interrupted operation: {lost!r}')
        db = sqlite3.connect(Path(root) / 'intake.db')
        old, new = db.execute(
            'SELECT work, phase, relations, prior, usage FROM intake ORDER BY sequence').fetchall()
        db.close()
        released = mode == 'draft'
        cancelled = mode == 'reply'
        expected = {}
        if released:
            expected[old[0]] = {'intent': 'unrelated', 'effect': 'release'}
        if cancelled:
            expected[old[0]] = {'intent': 'withdraw', 'decision': 'accept', 'effect': 'cancel'}
        if (old[1] != ('Cancelled' if cancelled else 'Waiting') or new[1] != 'Reasoning' or
                json.loads(new[2]) != expected):
            raise SystemExit('input review was only partially recorded')
        prior = [json.loads(line)['evidence'] for line in new[3].splitlines()]
        attempts = [*prior, json.loads(new[4])]
        if (len(prior) != {'compare': 0, 'draft': 1, 'decide': 1, 'reply': 2}[mode] or
                len({entry['request'] for entry in attempts}) != len(attempts) or
                any(entry['status'] != 'responded' for entry in prior) or
                attempts[-1]['status'] != 'pending' or 'original' in new[3]):
            raise SystemExit('review lost its independent reservation or leaked text')
        for step in range(2):
            resumed = relations(root, 'released' if released else 'cancelled' if cancelled else 'held')
            expected_calls = int(released and step == 0)
            if resumed.returncode or resumed.stdout.strip() != f'{lost.stdout.strip()} {expected_calls}':
                raise SystemExit(f'wrong restart after {mode}: {resumed!r}')
        db = sqlite3.connect(Path(root) / 'intake.db')
        with db:
            db.execute('UPDATE intake SET relations=? WHERE sequence=2',
                       (json.dumps({old[0]: {'intent': 'change', 'effect': 'hold'}}),))
        db.close()
        damaged = relations(root, 'held')
        if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
            raise SystemExit(f'corrupt relation accepted: {damaged!r}')


# Keep channel evidence outside Mira. Never manufacture a receipt from the DB.
def delivery(root, mode, proof=''):
    return subprocess.run([sys.argv[4], mode, root, proof], timeout=10,
                          capture_output=True, text=True)


def sent(body):
    return {'target': {'source': 'another', 'channel': 'remote', 'destination': 'other-device'},
            'text': body}


def delivery_row(root):
    db = sqlite3.connect(Path(root) / 'intake.db')
    try:
        return db.execute('SELECT phase, operation, outbound, usage, prior FROM intake '
                          'WHERE sequence = 1').fetchone()
    finally:
        db.close()


def delivery_position(root):
    db = sqlite3.connect(Path(root) / 'intake.db')
    try:
        return db.execute('SELECT sent_sequence FROM intake WHERE sequence=1').fetchone()[0]
    finally:
        db.close()


with tempfile.TemporaryDirectory() as root:
    if delivery(root, 'init', 'memory').returncode:
        raise SystemExit('cannot prepare delivery order fault')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        db.execute("CREATE TRIGGER block_take BEFORE UPDATE OF sent_sequence ON intake "
                   "BEGIN SELECT RAISE(ABORT,'blocked'); END")
    db.close()
    rejected = delivery(root, 'write-fail')
    if (rejected.returncode or not rejected.stdout or delivery_position(root) is not None or
            delivery_row(root)[0] != 'NotSent'):
        raise SystemExit(f'failed order write handed out a body or hid the error: {rejected!r}')


for crash, outcome in [('before', None), ('after', 'positive'), ('after', 'negative')]:
    with tempfile.TemporaryDirectory() as root:
        lost = delivery(root, crash)
        if lost.returncode != (54 if crash == 'before' else 55):
            raise SystemExit(f'channel did not reach {crash} take: {lost!r}')
        row = delivery_row(root)
        if delivery_position(root) != (None if crash == 'before' else 2):
            raise SystemExit('delivery position was not assigned at channel take')
        evidence = json.loads(row[4])
        proof = lost.stderr.strip()
        if (row[:2] != ('Sending', lost.stdout.strip()) or json.loads(row[2]) != sent('好') or
                len(row[3]) != 64 or (proof != row[3] if outcome else bool(proof)) or
                evidence['operation'] == row[1] or evidence['evidence']['status'] != 'responded'):
            raise SystemExit('missing channel preparation or previous model receipt')
        for mode in ['denied', 'mismatch', 'throw', 'revoked']:
            query = delivery(root, mode, '' if mode == 'mismatch' else proof)
            if (query.returncode or query.stdout != ('' if mode == 'denied' else lost.stdout)
                    or delivery_row(root) != row):
                raise SystemExit(f'{mode} changed an unresolved delivery: {query!r}')
        if not outcome:
            continue  # no handoff position or delivery evidence
        query = delivery(root, outcome, proof)
        expected = 'Delivered' if outcome == 'positive' else 'NotSent'
        if (query.returncode or query.stdout != lost.stdout or
                delivery_row(root) != (expected, *row[1:])):
            raise SystemExit(f'failed to settle only the original delivery: {query!r}')
        if outcome == 'positive':
            again = delivery(root, 'settled')
            if again.returncode or again.stdout:
                raise SystemExit(f'repeated a completed delivery: {again!r}')


def experiences(root):
    db = sqlite3.connect(Path(root) / 'intake.db')
    try:
        return db.execute('SELECT e.operation, e.binding, e.recorded_ms, i.original, i.outbound '
                          'FROM reply_experience AS e JOIN intake AS i ON i.work=e.work '
                          'AND i.operation=e.operation AND i.usage=e.binding').fetchall()
    finally:
        db.close()


# Fail the second half of publication, after the target row was inserted.
# Delivery itself must be durable; neither a partial experience nor a freed
# slot may survive. No new input or channel permission on subsequent opens.
with tempfile.TemporaryDirectory() as root:
    created = delivery(root, 'init', 'memory')
    if created.returncode:
        raise SystemExit(f'cannot prepare memory boundary: {created!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        db.execute("CREATE TRIGGER block_memory BEFORE UPDATE OF phase ON intake "
                   "WHEN NEW.phase='Delivered' AND EXISTS(SELECT 1 FROM reply_experience "
                   "WHERE operation=NEW.operation) BEGIN SELECT RAISE(ABORT,'blocked'); END")
    db.close()
    live = delivery(root, 'confirm', 'memory')
    if live.returncode != 56:
        raise SystemExit(f'did not stop after delivery and rollback: {live!r}')
    op, proof = live.stdout.split()
    row = delivery_row(root)
    if (row[:2] != ('Remembering', op) or row[3] != proof or
            json.loads(row[2]) != sent('final reply') or experiences(root)):
        raise SystemExit('incomplete experience visible or original delivery missing')
    if len(row[4].splitlines()) != 3 or 'fixture-private-output' in row[4]:
        raise SystemExit('lost tool feedback sequence or copied its private output')
    blocked = delivery(root, 'blocked', 'memory')
    if blocked.returncode or blocked.stdout or delivery_row(root) != row or experiences(root):
        raise SystemExit(f'blocked memory changed original operation: {blocked!r}')
    pending_history = delivery(root, 'history', 'memory')
    if pending_history.returncode or delivery_position(root) != 2 or experiences(root):
        raise SystemExit(f'confirmed delivery lost while memory blocked: {pending_history!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        db.execute('DROP TRIGGER block_memory')
    db.close()
    repair = delivery(root, 'repair', 'memory')
    recorded = experiences(root)
    if (repair.returncode or repair.stdout or delivery_row(root) != ('Delivered', *row[1:])
            or len(recorded) != 1):
        raise SystemExit(f'failed to finish just the original experience: {repair!r}')
    operation, binding, recorded_ms, original, answer = recorded[0]
    source = json.loads(original)
    if ((operation, binding) != (op, proof) or json.loads(answer) != sent('final reply') or recorded_ms <= 0 or
            source['input'] != {'source': 'someone', 'channel': 'local',
                                'destination': 'device', 'input_id': '1'} or
            source['text'] != 'first original'):
        raise SystemExit('experience not bound to its actual recipient and answer')
    again = delivery(root, 'repair', 'memory')
    if again.returncode or again.stdout or experiences(root) != recorded:
        raise SystemExit(f'settled reply was processed again: {again!r}')
    history = delivery(root, 'repaired-history', 'memory')
    if history.returncode or delivery_position(root) != 2 or experiences(root) != recorded:
        raise SystemExit(f'repair changed the original timeline: {history!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        if db.execute('SELECT sequence FROM intake ORDER BY sequence').fetchall() != [(1,), (3,), (4,)]:
            raise SystemExit('reopen did not restore the shared high-water mark')
        db.execute('UPDATE intake SET sent_sequence=5 WHERE sequence=1')
    db.close()
    damaged = delivery(root, 'repair', 'memory')
    if damaged.returncode != 1 or 'check failed: service' not in damaged.stderr:
        raise SystemExit(f'corrupt delivery order accepted: {damaged!r}')
    db = sqlite3.connect(Path(root) / 'intake.db')
    with db:
        db.execute('UPDATE intake SET sent_sequence=2 WHERE sequence=1')
        db.execute('DELETE FROM reply_experience')
    db.close()
    broken = delivery(root, 'repair', 'memory')
    if broken.returncode != 1 or 'check failed: service' not in broken.stderr or experiences(root):
        raise SystemExit(f'missing committed experience silently re-created: {broken!r}')

"""Exercise the CLI and its actual HTTP request across clean process lifetimes."""

from contextlib import closing
import json
import os
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
import tempfile
import uuid
from wsgiref.simple_server import make_server


def main(binary):
    requests = []
    save_input = '我喜欢简洁的回答。'
    correction_input = 'Please correct preference answer.style=详细'
    skip_input = '纠正偏好：answer.style=幽默'
    unchanged_input = '纠正偏好：answer.style=详细'
    interrupted_input = 'I prefer to communicate in Spanish.'
    select_inputs = {save_input, correction_input, unchanged_input, interrupted_input}

    def model(environ, start_response):
        body = json.loads(environ['wsgi.input'].read(int(environ['CONTENT_LENGTH'])))
        requests.append((environ['PATH_INFO'], body))
        message = {'role': 'assistant', 'content': 'Fixture answer.'}
        finish = 'stop'
        prefix = 'Request: Answer the user message.\n'
        user = next((item['content'][len(prefix):] for item in reversed(body['messages'])
                     if item['role'] == 'user' and item['content'].startswith(prefix)), '')
        if not any(item['role'] == 'tool' for item in body['messages']):
            tool_names = {tool['function']['name'] for tool in body.get('tools', [])}
            if user in select_inputs or user == skip_input:
                assert 'retain_preference' in tool_names, body
            tool = None
            if user in select_inputs:
                tool = 'retain_preference'
            elif 'inspect_file_size' in tool_names:
                tool = 'inspect_file_size'
            if tool:
                message = {'role': 'assistant', 'content': None, 'tool_calls': [{
                    'id': 'call-fixture', 'type': 'function',
                    'function': {'name': tool, 'arguments': '{}'},
                }]}
                finish = 'tool_calls'
        elif user == interrupted_input:
            message = {'role': 'assistant', 'content': None}
            finish = 'content_filter'
        response = json.dumps({
            'id': 'chatcmpl-fixture',
            'object': 'chat.completion',
            'created': 0,
            'model': 'fixture',
            'choices': [{'index': 0, 'message': message, 'finish_reason': finish}],
            'usage': {'prompt_tokens': 12, 'completion_tokens': 3, 'total_tokens': 15},
        }).encode()
        start_response('200 OK', [('Content-Type', 'application/json')])
        return [response]

    with tempfile.TemporaryDirectory() as root, make_server('127.0.0.1', 0, model) as server:
        server.timeout = 0.1
        environment = dict(os.environ, MIRA_MEMORY_MODEL='fixture', MIRA_MEMORY_API_KEY='local',
                           MIRA_MEMORY_API_PREFIX='/v1',
                           MIRA_MEMORY_ENDPOINT_ORIGIN=f'http://127.0.0.1:{server.server_port}')
        data_root = Path(root) / 'principal-one'
        data_root.mkdir()

        def chat(directory, message, new_session=False, file=None, expect_failure=False,
                 expect_model=True, expect_selection=False):
            args = [binary, str(directory)]
            if new_session:
                args.append('--new-session')
            if file is not None:
                args.extend(['--inspect-file', str(file)])
            request_count = len(requests)
            with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err, \
                    subprocess.Popen(args, env=environment,
                                     stdin=subprocess.PIPE, stdout=out, stderr=err) as process:
                try:
                    process.stdin.write(message.encode())
                    process.stdin.close()
                    for _ in range(150):
                        if process.poll() is not None:
                            break
                        server.handle_request()
                    assert process.poll() is not None, 'chat did not finish'
                finally:
                    if process.poll() is None:
                        process.kill()
                out.seek(0)
                err.seek(0)
                stdout, stderr = out.read().decode(), err.read().decode()
                assert process.returncode == int(expect_failure), (stdout, stderr)
                if not expect_failure:
                    expected_applied = 2 if file is not None else 1
                    assert 'Fixture answer.' in stdout and f'applied={expected_applied}' in stderr, (stdout, stderr)
                if not expect_model:
                    assert len(requests) == request_count, 'request reached the model'
                    return stdout, stderr, []
                expected_requests = 2 if file is not None or expect_selection else 1
                assert len(requests) == request_count + expected_requests, (stderr, requests[request_count:])
                assert requests[-1][0] == '/v1/chat/completions', requests
                return stdout, stderr, requests[-1][1]['messages']

        _, first, first_request = chat(data_root, 'The task label is Juniper-421.\n')
        assert any('Juniper-421' in message['content'] for message in first_request)
        saved_answer, saved, save_request = chat(data_root, save_input + '\n', expect_selection=True)
        assert saved_answer.strip() == 'Fixture answer.' and 'decision=agent' in saved, (saved_answer, saved)
        assert any(item['role'] == 'tool' and 'selected_for_settlement' in item['content']
                   for item in save_request), save_request
        user_turns = [message['content'] for message in save_request if message['role'] == 'user']
        assistant_turns = [message['content'] for message in save_request if message['role'] == 'assistant']
        assert 'Juniper-421' in user_turns[0] and save_input in user_turns[1], save_request
        assert any('Fixture answer.' in turn for turn in assistant_turns), save_request
        assert first.split('conversation-index session=')[1].split()[0] == saved.split(
            'conversation-index session=')[1].split()[0], (first, saved)
        preference = re.search(r'preference record=([0-9a-f]+) version=(\d+)', saved)
        assert preference, saved
        _, recalled, recall_messages = chat(data_root, 'How do I plan my work today?\n', new_session=True)
        recall_request = json.dumps(recall_messages, ensure_ascii=False)
        assert 'How do I plan my work today?' in recall_request
        assert 'answer.style=简洁' in recall_request, recall_request
        assert 'Juniper-421' not in recall_request
        assert 'conversation answered' not in recall_request, recall_request
        use = re.search(r'memory-use request=([0-9a-f]+) scope=[0-9a-f]+ '
                        r'record=([0-9a-f]+) version=(\d+)', recalled)
        assert use and use.groups()[1:] == preference.groups(), recalled
        with sqlite3.connect(data_root / 'memory.db') as db:
            episodes = db.execute('''SELECT r.subject_id, p.event_id, r.statement
                FROM memory_records r JOIN memory_provenance p ON p.record_id = r.id
                WHERE r.scope_kind = 'session' AND r.kind = 'episode' ''').fetchall()
            assert len(episodes) == 3 and len({row[0] for row in episodes}) == 2, episodes
            assert all(statement == f'episode {event}=conversation answered'
                       for _, event, statement in episodes), episodes
            assert db.execute('''SELECT request_id FROM memory_use_requests
                WHERE record_id = ? AND version = ?''', preference.groups()).fetchall() == [(use[1],)]
        correction_answer, corrected, _ = chat(data_root, correction_input + '\n', expect_selection=True)
        current = re.search(r'preference record=([0-9a-f]+) version=(\d+)', corrected)
        assert current and 'decision=agent' in corrected, corrected
        assert current[1] != preference[1] and current[2] == '1', corrected
        assert correction_answer.strip() == 'Fixture answer.', correction_answer
        _, skipped, _ = chat(data_root, skip_input + '\n')
        assert 'decision=agent' not in skipped and 'preference record=' not in skipped, skipped
        _, unchanged, _ = chat(data_root, unchanged_input + '\n', expect_selection=True)
        assert 'preference unchanged decision=agent' in unchanged, unchanged
        _, interrupted, _ = chat(data_root, interrupted_input + '\n',
                                 expect_failure=True, expect_selection=True)
        assert 'decision=agent' not in interrupted, interrupted
        _, current_recall, current_messages = chat(
            data_root, 'What is the next step?\n', new_session=True)
        current_request = json.dumps(current_messages, ensure_ascii=False)
        assert 'answer.style=详细' in current_request, current_request
        assert 'answer.style=简洁' not in current_request and 'answer.style=幽默' not in current_request, \
            current_request
        current_use = re.search(r'memory-use request=([0-9a-f]+) scope=[0-9a-f]+ '
                                r'record=([0-9a-f]+) version=(\d+)', current_recall)
        assert current_use and current_use.groups()[1:] == current.groups(), current_recall

        with sqlite3.connect(data_root / 'memory.db') as db:
            assert db.execute('SELECT status FROM memory_records WHERE id = ?',
                              (preference[1],)).fetchall() == [('superseded',)]
            assert db.execute('SELECT supersedes, version, verification FROM memory_records WHERE id = ?',
                              (current[1],)).fetchall() == [(preference[1], int(current[2]), 'unverified')]
            assert db.execute("SELECT count(*) FROM memory_records WHERE kind = 'preference'").fetchone() == (2,)

        identity_path = data_root / 'principal'
        original_identity = identity_path.read_text()
        tenant, _, host = original_identity.splitlines()
        identity_path.write_text(f'{tenant}\n{uuid.uuid4().hex}\n{host}\n')
        _, _, other_messages = chat(data_root, 'How do I plan my work today?\n')
        other_request = json.dumps(other_messages, ensure_ascii=False)
        assert 'answer.style=' not in other_request and 'Juniper-421' not in other_request, other_request
        identity_path.write_text(original_identity)

        def erase():
            # No model configuration or HTTP servicing is needed for a host data command.
            local_environment = {key: value for key, value in os.environ.items()
                                 if not key.startswith('MIRA_MEMORY_')}
            result = subprocess.run([binary, str(data_root), '--forget-preference', 'answer.style'],
                                    env=local_environment, stdin=subprocess.DEVNULL,
                                    capture_output=True, text=True, timeout=15)
            assert result.returncode == 0, (result.stdout, result.stderr)
            return result.stdout

        erased = erase()
        assert re.search(r'operation=[0-9a-f]+', erased), erased
        assert f'record={current[1]} version={current[2]} status=Complete records=1 versions=1' \
            in erased, erased
        assert 'status=not-found' in erase()
        with sqlite3.connect(data_root / 'memory.db') as db:
            assert db.execute('SELECT id FROM memory_records WHERE id = ?', (current[1],)).fetchall() == []
            assert db.execute('SELECT version FROM memory_versions WHERE record_id = ?',
                              (current[1],)).fetchall() == []
        _, after_erasure, after_messages = chat(data_root, 'What is the next step?\n', new_session=True)
        assert 'answer.style=' not in json.dumps(after_messages, ensure_ascii=False), after_messages
        assert f'record={current[1]}' not in after_erasure, after_erasure


        history_root = Path(root) / 'long-conversation'
        history_root.mkdir()
        early = 'The Alderlock cabinet code is Marigold-739.'
        chat(history_root, early + '\n')
        last_messages = []
        for index in range(1, 18):
            _, _, last_messages = chat(history_root, f'Lavender delivery {index:02d}.\n')
        assert all('Marigold-739' not in message['content'] for message in last_messages), last_messages

        question = 'What was the Alderlock cabinet code?'
        _, _, found = chat(history_root, question + '\n')
        user_turns = [message['content'] for message in found if message['role'] == 'user']
        assert sum(early in turn for turn in user_turns) == 1, found
        assert early in user_turns[0] and 'Lavender delivery 17.' in user_turns[-2], found
        assert question in user_turns[-1], found
        assert any(message['role'] == 'assistant' and 'Fixture answer.' in message['content']
                   for message in found), found

        _, _, new_history = chat(history_root, question + '\n', new_session=True)
        assert all('Marigold-739' not in message['content'] for message in new_history), new_history


        task_root = Path(root) / 'file-task'
        task_root.mkdir()
        inspected = Path(root) / 'inspection.bin'
        inspected.write_bytes(b'x' * 7319)
        _, task_log, tool_messages = chat(task_root, 'Measure file size. Answer only ACK.\n',
                                          file=inspected)
        assert '7319' in next(item['content'] for item in tool_messages if item['role'] == 'tool')
        publication = re.search(r'file-observation event=([0-9a-f]+)', task_log)
        assert publication, task_log
        with closing(sqlite3.connect(task_root / 'memory.db')) as db:
            records = db.execute('''SELECT id, version, statement, verification FROM memory_records
                WHERE scope_kind = 'session' AND kind = 'environment-fact' ''').fetchall()
            assert len(records) == 1, records
            record, version, statement, verification = records[0]
            assert (statement, verification) == ('file.size_bytes.observed=7319', 'verified'), records
            origins = db.execute('SELECT event_id FROM memory_provenance WHERE record_id = ?',
                                 (record,)).fetchall()
            assert len(origins) == 2 and (publication[1],) in origins, origins
        inspected.unlink()
        question = 'What file size in bytes was observed?\n'
        _, recalled, recalled_messages = chat(task_root, question)
        assert any(statement in item['content'] for item in recalled_messages), recalled_messages
        assert f'record={record} version={version}' in recalled, recalled
        assert all(item['role'] != 'tool' for item in recalled_messages), recalled_messages
        _, failed, _ = chat(task_root, 'Measure file size.\n', file=inspected, expect_failure=True)
        assert 'file inspection did not produce a verified observation' in failed, failed
        assert 'file-observation event=' not in failed, failed
        with closing(sqlite3.connect(task_root / 'memory.db')) as db:
            assert db.execute("SELECT id FROM memory_records WHERE kind = 'environment-fact'").fetchall() == [(record,)]


        # Erase the session that owns the verified file observation and history.
        # The separate control entry accepts no dialogue and opens no model transport.
        session_path = next(task_root.glob('session-*'))
        first_session = session_path.read_text().strip()
        local_environment = {key: value for key, value in os.environ.items()
                             if not key.startswith('MIRA_MEMORY_')}

        def erase_session(*args):
            return subprocess.run([binary, str(task_root), '--forget-session-memory', *args],
                                  env=local_environment, stdin=subprocess.DEVNULL,
                                  capture_output=True, text=True, timeout=15)

        erased = erase_session()
        assert erased.returncode == 0, (erased.stdout, erased.stderr)
        operation = re.search(fr'session={first_session} operation=([0-9a-f]{{32}})', erased.stdout)
        assert operation and 'status=Complete' in erased.stdout and \
            'conversation-index=erased' in erased.stdout, erased.stdout
        with closing(sqlite3.connect(task_root / 'memory.db')) as db:
            assert not db.execute('SELECT id FROM memory_records WHERE id = ?', (record,)).fetchall()
            assert not db.execute('SELECT version FROM memory_versions WHERE record_id = ?',
                                  (record,)).fetchall()
        with closing(sqlite3.connect(task_root / 'conversation.db')) as db:
            projection = db.execute('SELECT owner, entries, anchor FROM conversation_sessions '
                                    'WHERE session = ?', (first_session,)).fetchone()
            assert projection and projection[1:] == (0, ''), projection
            assert not db.execute('SELECT id FROM conversation_segments WHERE owner = ?',
                                  (projection[0],)).fetchall()
            assert db.execute('SELECT count(*) FROM conversation_erasures').fetchone() == (1,)
        chat(task_root, question, expect_failure=True, expect_model=False)
        _, fresh_log, fresh_messages = chat(task_root, question, new_session=True)
        assert all('7319' not in item['content'] for item in fresh_messages), fresh_messages
        assert f'record={record}' not in fresh_log, fresh_log
        other_session = session_path.read_text().strip()
        rejected = erase_session(other_session, operation[1])
        assert rejected.returncode == 1, (rejected.stdout, rejected.stderr)
        assert 'status=Complete' not in rejected.stdout, rejected.stdout
        replayed = erase_session(first_session, operation[1])
        assert replayed.returncode == 0 and replayed.stdout == erased.stdout, \
            (replayed.stdout, replayed.stderr)
        assert session_path.read_text().strip() == other_session


if __name__ == '__main__':
    main(sys.argv[1])

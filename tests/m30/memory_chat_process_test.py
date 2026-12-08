"""Exercise the CLI and its actual HTTP request across clean process lifetimes."""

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

    def model(environ, start_response):
        body = json.loads(environ['wsgi.input'].read(int(environ['CONTENT_LENGTH'])))
        requests.append((environ['PATH_INFO'], body))
        response = json.dumps({
            'id': 'chatcmpl-fixture',
            'object': 'chat.completion',
            'created': 0,
            'model': 'fixture',
            'choices': [{'index': 0, 'message': {'role': 'assistant', 'content': 'Fixture answer.'},
                         'finish_reason': 'stop'}],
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

        def chat(directory, message, new_session=False):
            args = [binary, str(directory)]
            if new_session:
                args.append('--new-session')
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
                assert process.returncode == 0, (stdout, stderr)
                assert 'Fixture answer.' in stdout and 'applied=1' in stderr, (stdout, stderr)
                assert len(requests) == request_count + 1, requests
                assert requests[-1][0] == '/v1/chat/completions', requests
                return stderr, requests[-1][1]['messages']

        first, first_request = chat(data_root, 'The task label is Juniper-421.\n')
        assert any('Juniper-421' in message['content'] for message in first_request)
        saved, save_request = chat(data_root, '请记住偏好：answer.style=简洁\ny\n')
        user_turns = [message['content'] for message in save_request if message['role'] == 'user']
        assistant_turns = [message['content'] for message in save_request if message['role'] == 'assistant']
        assert 'Juniper-421' in user_turns[0] and '请记住偏好：answer.style=简洁' in user_turns[1], save_request
        assert any('Fixture answer.' in turn for turn in assistant_turns), save_request
        assert first.split('conversation-index session=')[1].split()[0] == saved.split(
            'conversation-index session=')[1].split()[0], (first, saved)
        preference = re.search(r'preference record=([0-9a-f]+) version=(\d+)', saved)
        assert preference, saved
        recalled, recall_messages = chat(data_root, 'How do I plan my work today?\n', new_session=True)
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
        identity_path = data_root / 'principal'
        tenant, _, host = identity_path.read_text().splitlines()
        identity_path.write_text(f'{tenant}\n{uuid.uuid4().hex}\n{host}\n')
        _, other_messages = chat(data_root, 'How do I plan my work today?\n')
        other_request = json.dumps(other_messages, ensure_ascii=False)
        assert 'answer.style=简洁' not in other_request and 'Juniper-421' not in other_request, other_request


if __name__ == '__main__':
    main(sys.argv[1])

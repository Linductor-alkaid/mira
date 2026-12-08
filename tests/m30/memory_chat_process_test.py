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

        def chat(directory, message):
            request_count = len(requests)
            with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err, \
                    subprocess.Popen([binary, str(directory)], env=environment,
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
                return stderr, json.dumps(requests[-1][1]['messages'], ensure_ascii=False)

        first, first_request = chat(data_root, 'What is 6 x 7?\n')
        assert 'What is 6 x 7?' in first_request
        saved, save_request = chat(data_root, '请记住偏好：answer.style=简洁\ny\n')
        assert '请记住偏好：answer.style=简洁' in save_request
        preference = re.search(r'preference record=([0-9a-f]+) version=(\d+)', saved)
        assert preference, saved
        recalled, recall_request = chat(data_root, 'How do I plan my work today?\n')
        assert 'How do I plan my work today?' in recall_request
        assert 'answer.style=简洁' in recall_request, recall_request
        assert 'What is 6 x 7?' not in recall_request
        assert 'conversation answered' not in recall_request, recall_request
        use = re.search(r'memory-use request=([0-9a-f]+) scope=[0-9a-f]+ '
                        r'record=([0-9a-f]+) version=(\d+)', recalled)
        assert use and use.groups()[1:] == preference.groups(), recalled
        with sqlite3.connect(data_root / 'memory.db') as db:
            episodes = db.execute('''SELECT r.subject_id, p.event_id, r.statement
                FROM memory_records r JOIN memory_provenance p ON p.record_id = r.id
                WHERE r.scope_kind = 'session' AND r.kind = 'episode' ''').fetchall()
            sessions = {re.search(r'memory-record session=([0-9a-f]+)', log)[1]
                        for log in (first, saved, recalled)}
            assert len(sessions) == len(episodes) == len({row[0] for row in episodes}) == 3, episodes
            assert all(statement == f'episode {event}=conversation answered'
                       for _, event, statement in episodes), episodes
            assert db.execute('''SELECT request_id FROM memory_use_requests
                WHERE record_id = ? AND version = ?''', preference.groups()).fetchall() == [(use[1],)]
        identity_path = data_root / 'principal'
        tenant, _, host = identity_path.read_text().splitlines()
        identity_path.write_text(f'{tenant}\n{uuid.uuid4().hex}\n{host}\n')
        _, other_request = chat(data_root, 'How do I plan my work today?\n')
        assert 'answer.style=简洁' not in other_request, other_request


if __name__ == '__main__':
    main(sys.argv[1])

"""Use the public CLI and real loopback HTTP transport, not a second host loop."""

from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


class Chat(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        request = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        requests.append((self.path, request))
        message = {'role': 'assistant', 'reasoning': 'private', 'content': 'not a publication'}
        if len(requests) == 1:
            message.update(content=None, reasoning_content='mirror')
        if len(requests) in (2, 3):
            message.update(content=None, tool_calls=[{
                'id': 'publish1', 'type': 'function', 'function': {
                    'name': 'publish_external',
                    'arguments': json.dumps({'destination': 'stdout', 'content': 'visible'}),
                },
            }])
        finish = 'tool_calls' if 'tool_calls' in message else 'stop'
        if len(requests) <= 2:
            finish = 'length'
        data = json.dumps({'id': 'chat', 'model': 'local-chat',
                           'choices': [{'index': 0, 'message': message, 'finish_reason': finish}],
                           'usage': {'prompt_tokens': 100, 'completion_tokens': 10,
                                     'total_tokens': 110}}).encode()
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)


env = {k: v for k, v in os.environ.items() if not k.startswith('MIRA_MEMORY_')}
env['MIRA_MEMORY_AGENT_ID'] = '0123456789abcdef0123456789abcdef'
with tempfile.TemporaryDirectory() as root, HTTPServer(('127.0.0.1', 0), Chat) as server:
    exe = [sys.argv[1], root]
    invalid = subprocess.run(exe + ['--inspect-file'], env=env, input='', text=True,
                             capture_output=True, timeout=10)
    assert invalid.returncode == 2 and 'Usage:' in invalid.stderr and not any(Path(root).iterdir())
    missing = subprocess.run(exe, env=env, input='', text=True, capture_output=True, timeout=10)
    assert missing.returncode == 1 and 'model factory failed' in missing.stderr, missing
    env.update(MIRA_MEMORY_ENDPOINT_ORIGIN=f'http://127.0.0.1:{server.server_port}',
               MIRA_MEMORY_API_KEY='local', MIRA_MEMORY_MODEL='local-chat')
    server.timeout = 5
    requests = []
    with subprocess.Popen(exe + ['--message-ids'], env=env, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as proc:
        try:
            proc.stdin.write('id\thello\nid\thello\n')
            proc.stdin.flush()
            for turn in range(4):
                server.handle_request()
                if len(requests) <= turn:
                    break
            out, err = proc.communicate(timeout=10)
        finally:
            if proc.poll() is None:
                proc.kill()
    assert proc.returncode == 0 and out == 'visible\n', (out, err, requests)
    accepted = [line for line in err.splitlines() if line.startswith('accepted:')]
    assert len(accepted) == 2 and accepted[0] == accepted[1], err
    assert [path for path, _ in requests] == ['/v1/chat/completions'] * 4, requests
    assert not any(m['role'] == 'tool' for _, req in requests[:3] for m in req['messages'])
    messages = requests[-1][1]['messages']
    assert any(m['role'] == 'tool' and m['tool_call_id'] == 'publish1' for m in messages)
    assert 'private' not in json.dumps(messages) and 'mirror' not in json.dumps(messages)
    again = subprocess.run(exe + ['--message-ids'], env=env, input='id\thello\n', text=True,
                           capture_output=True, timeout=10)
    assert again.returncode == 0 and not again.stdout and accepted[0] in again.stderr, again

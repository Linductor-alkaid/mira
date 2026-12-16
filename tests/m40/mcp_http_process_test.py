"""Standalone MCP HTTP server. Exercise the installed wire boundary over loopback."""
import collections
import http.server
import json
import subprocess
import sys
import time

VERSION = '2025-11-25'
requests = collections.defaultdict(list)
failures = []
generations = collections.Counter()
resumes = {}
streams = {}
watches = collections.Counter()
resume_paths = ('/resume', '/resume-eof', '/resume-id', '/resume-session', '/resume-loop', '/resume-bad', '/resume-change', '/resume-limit', '/resume-cancel')


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def respond(self, status, data=b'', media='application/json', **headers):
        self.send_response(status)
        self.send_header('Content-Type', media)
        self.send_header('Content-Length', str(len(data)))
        for key, value in headers.items():
            self.send_header(key, value)
        self.end_headers()
        self.wfile.write(data)

    def check_session(self):
        assert self.headers.get('MCP-Protocol-Version') == VERSION
        expected = None if self.path == '/stateless' else 's-' + self.path[1:]
        if expected:
            expected += '-' + str(generations[self.path])
        assert self.headers.get('Mcp-Session-Id') == expected

    def do_DELETE(self):
        self.check_session()
        if self.path in streams:
            with streams.pop(self.path) as stream:
                stream.settimeout(1)
                assert stream.recv(1) == b''
        requests[self.path].append('delete')
        self.respond(405 if self.path == '/changed' else 204)

    def do_GET(self):
        if self.path == '/exception':
            return self.respond(200,b'data: example\n\n','text/event-stream')
        if self.path.startswith('/signal/'):
            target = self.path[len('/signal'):]
            stream = streams[target]
            if target == '/watch-drop':
                streams.pop(target).close()
            elif target == '/watch-invalid':
                stream.sendall(b'data: {"jsonrpc":"2.0","id":"1","result":{}}\n\n')
            else:
                stream.sendall(b'data: {"jsonrpc":"2.0","method":"notifications/tools/')
                stream.sendall(b'list_changed"}\n\n')
            return self.respond(204)
        self.check_session()
        assert self.headers.get_all('Accept') == ['text/event-stream']
        if self.path.startswith('/watch'):
            assert 'Last-Event-ID' not in self.headers
            assert requests[self.path] == ['initialize', 'notifications/initialized']
            watches[self.path] += 1
            if self.path == '/watch-405':
                return self.respond(405)
            if self.path == '/watch-media':
                return self.respond(200)
            if self.path == '/watch-stall':
                self.connection.settimeout(2)
                assert self.connection.recv(1) == b''
                return
            self.send_response(200)
            self.send_header('Content-Type', 'text/event-stream')
            self.end_headers()
            self.wfile.write(b'data: {"jsonrpc":"2.0","method":"notifications/message"}\n\n')
            streams[self.path] = self.connection
            return
        assert self.headers.get_all('Last-Event-ID') == ['page:2']
        assert self.path in resumes
        requests[self.path].append('resume')
        reply = resumes.pop(self.path)
        if self.path == '/resume-cancel':
            self.connection.settimeout(2)
            assert self.connection.recv(1) == b''
            return
        if self.path == '/resume-id':
            reply['id'] = 'other'
        extra = {'Mcp-Session-Id': 'wrong'} if self.path == '/resume-session' else {}
        data = f'data: {json.dumps(reply)}\n\n'
        if self.path == '/resume-loop':
            data = 'id: 3\ndata:\n\n'
        if self.path == '/resume-limit':
            data = ':' + 'x' * 950 + '\n' + data
        self.respond(200, data.encode(), 'text/event-stream', **extra)

    def do_POST(self):
        assert self.headers['Content-Type'] == 'application/json'
        assert self.headers['Accept'] == 'application/json, text/event-stream'
        msg = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        assert msg['jsonrpc'] == '2.0'
        method = msg['method']
        params = msg['params']
        if method == 'initialize':
            generations[self.path] += 1
            if self.path == '/drop' and generations[self.path] == 2:
                assert requests[self.path].count('tools/call') == 1
                assert requests[self.path][-1] == 'delete'
                requests[self.path].clear()
        events = requests[self.path]
        events.append(method)
        headers = {}
        reply = {'jsonrpc': '2.0', 'id': msg.get('id')}
        if method == 'initialize':
            assert len(events) == 1 and not self.headers.get('Mcp-Session-Id')
            assert params['protocolVersion'] == VERSION and params['capabilities'] == {}
            if self.path == '/redirect':
                return self.respond(307, Location='/forbidden')
            if self.path != '/stateless':
                headers['Mcp-Session-Id'] = 'bad id' if self.path == '/badtoken' else f's-{self.path[1:]}-{generations[self.path]}'
            if self.path == '/wrongid':
                reply['id'] = 'wrong'
            reply['result'] = {'protocolVersion': 'old' if self.path == '/version' else VERSION,
                               'capabilities': {'tools': {}}, 'instructions': 'PRIVATE',
                               'serverInfo': {'name': 'fixture', 'version': '1'}}
            if self.path.startswith('/watch'):
                reply['result']['capabilities']['tools']['listChanged'] = True
        else:
            self.check_session()
            if method == 'notifications/initialized':
                assert 'id' not in msg and len(events) == 2
                return self.respond(202)
            if method == 'tools/list':
                assert len(events) in (3, 4)
                first = len(events) == 3
                assert params == ({} if first else {'cursor': 'opaque'})
                tool = {'name': 'hidden' if first else 'remote_read', 'description': 'Read status',
                        'inputSchema': {'type': 'object', 'additionalProperties': False},
                        'annotations': {'readOnlyHint': 'yes' if self.path == '/annotation' else True}}
                reply['result'] = {'tools': [tool]}
                if first or self.path == '/cycle':
                    reply['result']['nextCursor'] = 'opaque'
            else:
                assert method == 'tools/call' and params == {'name': 'remote_read', 'arguments': {}}
                count = events.count(method)
                if self.path == '/drop' and generations[self.path] == 1:
                    return
                if self.path == '/watch-active':
                    streams[self.path].sendall(b'data: {"jsonrpc":"2.0","method":"notifications/tools/list_changed"}\n\n')
                    self.connection.settimeout(2)
                    assert self.connection.recv(1) == b''
                    return
                if self.path == '/expired':
                    return self.respond(404)
                if self.path == '/mismatch':
                    reply['id'] = 'other'
                reply['result'] = {'content': [], 'structuredContent': {'remote': True}}
                if self.path in resume_paths:
                    data = b'id: page:2\ndata:\n\n'
                    if self.path == '/resume-bad':
                        data = b'id: unsafe\tvalue\ndata:\n\n'
                    elif self.path == '/resume-change':
                        data += b'data: {"jsonrpc":"2.0","method":"notifications/tools/list_changed"}\n\n'
                    else:
                        resumes[self.path] = reply
                    data += b'id: unfinished\ndata: {"jsonrpc":'
                    if self.path == '/resume-eof':
                        self.send_response(200)
                        self.send_header('Content-Type', 'text/event-stream')
                        self.send_header('Content-Length', str(len(data)+50))
                        self.end_headers()
                        self.wfile.write(data)
                        return
                    return self.respond(200, data, 'text/event-stream')
                if count == 2 or self.path == '/changed':
                    reply['result'] = {'content': [{'type': 'text', 'text': 'hello', '_meta': {'note': 'PRIVATE'}}]}
                    event = 'notifications/tools/list_changed' if self.path == '/changed' else 'notifications/progress'
                    notice = {'jsonrpc': '2.0', 'method': event}
                    data = f'id: 1\ndata:\n\ndata: {json.dumps(notice)}\n\ndata: {json.dumps(reply)}\n\n'
                    return self.respond(200, data.encode(), 'text/event-stream; charset=utf-8')
                if count == 3:
                    reply['result'] = {'content': [{'type': 'text', 'text': 'PRIVATE'}], 'isError': True}
                if count == 4:
                    del reply['result']
                    reply['error'] = {'code': -32602, 'message': 'PRIVATE'}
                if count >= 5:
                    # Withhold the reply until the client releases its socket.
                    self.connection.settimeout(2)
                    assert self.connection.recv(1) == b''
                    return
        self.respond(200, json.dumps(reply).encode(), **headers)


class Server(http.server.HTTPServer):
    def shutdown_request(self, request):
        # Keep SSE sockets open while this single-threaded fixture handles POST.
        if request not in streams.values():
            super().shutdown_request(request)

    def handle_error(self, request, client_address):
        failures.append(client_address)
        super().handle_error(request, client_address)


if __name__ == '__main__':
    with Server(('127.0.0.1', 0), Handler) as server:
        server.timeout = 0.1
        endpoint = f'http://127.0.0.1:{server.server_port}'
        managed = sys.argv[2:] == ['managed']
        with subprocess.Popen([sys.argv[1], endpoint + ('/managed' if managed else '')]) as process:
            deadline = time.monotonic() + 45
            while process.poll() is None and time.monotonic() < deadline:
                server.handle_request()
            if process.poll() is None:
                process.kill()
            assert process.wait() == 0 and not failures, requests
    if managed:
        assert requests['/managed'] == ['initialize', 'notifications/initialized', 'tools/list',
                                        'tools/list', 'tools/call', 'delete'], requests
        sys.exit(0)
    assert '/forbidden' not in requests and generations['/drop'] == 2
    assert not resumes, resumes
    assert not watches['/watch-full'] and not watches['/watch-rejected']
    for path in ('/watch', '/watch-405', '/watch-invalid', '/watch-drop', '/watch-close', '/watch-timeout', '/watch-active'):
        assert watches[path] == 1 and requests[path].count('tools/call') == 1, requests
        assert requests[path][-1] == 'delete'
    assert set(streams) == {'/watch-shutdown'}
    streams.pop('/watch-shutdown').close()
    for path in resume_paths + ('/ok', '/drop', '/expired', '/mismatch', '/changed', '/stateless'):
        assert requests[path].count('tools/call') == (6 if path == '/ok' else 1), requests
        assert requests[path].count('delete') == (0 if path == '/stateless' else 1), requests

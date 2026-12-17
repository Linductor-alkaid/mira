#!/usr/bin/python3
"""Local MCP fixture. With no arguments it serves the signed Mirage sample."""
import json
import os
import signal
import sys
import time

mode = sys.argv[1] if len(sys.argv) > 1 else 'ok'
assert not {'HOME', 'PATH', 'FIXTURE_TOKEN', 'MCP_SECRET'}.intersection(os.environ)
if len(sys.argv) > 2:
    assert sys.argv[2] == 'literal $HOME; *'
    assert not os.path.exists('/proc/self/fd/' + sys.argv[3])
print('PRIVATE', file=sys.stderr)


def notify(method):
    print(json.dumps(dict(jsonrpc='2.0', method=method)), flush=True)


for line in sys.stdin:
    request = json.loads(line)
    method = request['method']
    assert request['jsonrpc'] == '2.0'
    if method == 'notifications/initialized':
        assert 'id' not in request
        continue
    if method == 'initialize':
        if mode == 'stall':
            time.sleep(10)
        assert request['params']['protocolVersion'] == '2025-11-25'
        result = dict(protocolVersion='2025-11-25', serverInfo=dict(name='fixture', version='1'),
                      capabilities=dict(tools=dict(listChanged=True)))
    elif method == 'tools/list':
        second = request['params'].get('cursor') == 'next'
        tool = dict(name='remote_read' if second else 'hidden', description='Read status',
                    annotations=dict(readOnlyHint=True),
                    inputSchema=dict(type='object', additionalProperties=False))
        result = dict(tools=[tool])
        if not second:
            result['nextCursor'] = 'next'
    else:
        assert method == 'tools/call' and request['params'] == dict(name='remote_read', arguments={})
        if mode in ('cancel', 'timeout', 'revoke'):
            signal.signal(signal.SIGTERM, signal.SIG_IGN)
            time.sleep(10)
        if mode == 'drop':
            sys.exit(0)
        if mode == 'oversize':
            print('x' * 4200000, flush=True)
        if mode == 'changed':
            notify('notifications/tools/list_changed')
        if mode == 'wrong':
            request['id'] = 'unexpected'
        notify('notifications/progress')
        result = dict(structuredContent=dict(remote=True), content=[], _meta=dict(secret='PRIVATE'))
    response = json.dumps(dict(jsonrpc='2.0', id=request['id'], result=result))
    sys.stdout.write(response[:5])
    sys.stdout.flush()
    print(response[5:], flush=True)
    if mode.startswith('idle') and method == 'tools/list' and second:
        time.sleep(.2)
        if mode == 'idle_changed':
            notify('notifications/tools/list_changed')
        else:
            break

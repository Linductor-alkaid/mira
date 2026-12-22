"""Offline preparation must agree with the independently signed HTTP fixture."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


tools = [dict(name=name, description='Read status', annotations=dict(readOnlyHint=True),
              inputSchema=dict(type='object', additionalProperties=False))
         for name in ('hidden', 'remote_read')]
expected = 'cf77cd1920fb1c7d143c39a49a9a3f06263fa4cb73e35237bd4baa07bc363daa'


def digest(document, slots='1', size='4096', reject=False):
    path.write_text(json.dumps(document))
    result = subprocess.run([sys.argv[1], 'fixture.mcp', 'fixture', slots, size, str(path)],
                            text=True, capture_output=True, timeout=5)
    if reject:
        assert result.returncode in (1, 2) and not result.stdout, result
        assert 'private' not in result.stderr
    else:
        assert result.returncode == 0, result
        return result.stdout.strip()


with tempfile.TemporaryDirectory() as root:
    path = Path(root) / 'tools.json'
    assert digest(tools) == expected
    assert digest(tools, size='4097') != expected
    assert digest(tools[:1]) != expected
    assert digest([dict(tools[0], description='changed'), tools[1]]) != expected
    for name in ('wait', 'deliver-follow.up', 'spawn_agent', 'run_workflow', 'web.search',
                 'exec', 'read', 'write', 'edit', 'grep', 'computer_use', 'remote.read', 'remote-read'):
        digest([dict(tools[0], name=name), tools[1]], reject=True)
    digest([dict(tools[0], name='1.status'), dict(tools[1], name='tool_1_status')], reject=True)
    for invalid in ([], tools * 2, {'tools': tools, 'nextCursor': 'private'},
                    [dict(tools[0], annotations={'readOnlyHint': 'private'})]):
        digest(invalid, reject=True)
    for limit in ('0', '-1', '1x', '4294967296'):
        digest(tools, slots=limit, reject=True)

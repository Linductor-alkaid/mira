"""B01 is a contract build: the terminal must not start the old service."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


env = {k: v for k, v in os.environ.items() if not k.startswith('MIRA_MEMORY_')}
env['MIRA_MEMORY_AGENT_ID'] = '0123456789abcdef0123456789abcdef'
with tempfile.TemporaryDirectory() as root:
    for flags, expected, diagnostic in [
        ([], 1, 'Persistent intake is not available'),
        (['--message-ids'], 1, 'Persistent intake is not available'),
        (['--inspect-file'], 2, 'Usage:'),
    ]:
        result = subprocess.run([sys.argv[1], root, *flags], env=env, input='id\thello\n',
                                text=True, capture_output=True, timeout=10)
        if (result.returncode != expected or diagnostic not in result.stderr or result.stdout
                or any(Path(root).iterdir())):
            raise SystemExit(f'unexpected contract behavior {flags}: {result!r}')

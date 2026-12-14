#!/usr/bin/env python3
"""Wait for Mira CI on a commit, then notify once. Run in the checkout with gh authenticated."""

import argparse
import json
import shutil
import subprocess
import time


def wait_for_ci(sha, pr):
    events = ('push', 'pull_request') if pr else ('push',)
    endpoint = f'repos/{{owner}}/{{repo}}/actions/workflows/ci.yml/runs?head_sha={sha}&per_page=100'
    deadline = time.monotonic() + 3 * 3600
    errors = 0
    while time.monotonic() < deadline:
        try:
            data = subprocess.check_output(['gh', 'api', endpoint], timeout=45)
            runs = json.loads(data)['workflow_runs']
            errors = 0
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired, ValueError):
            errors += 1
            if errors >= 4:
                return 2, 'GitHub API unavailable after four attempts'
            time.sleep(60)
            continue
        latest = {}
        for run in runs:
            event = run['event']
            if run['head_sha'] != sha or event not in events:
                continue
            if event == 'pull_request' and not any(p['number'] == pr for p in run['pull_requests']):
                continue
            if event not in latest or run['id'] > latest[event]['id']:
                latest[event] = run
        if all(e in latest and latest[e]['status'] == 'completed' for e in events):
            failed = any(latest[e]['conclusion'] != 'success' for e in events)
            return int(failed), '\n'.join(
                f"{e} {latest[e]['conclusion']} {latest[e]['html_url']}" for e in events)
        time.sleep(120)
    return 2, 'Timed out waiting for ' + ', '.join(events)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('commit', nargs='?', default='HEAD')
    parser.add_argument('--pr', type=int, help='also require the pull_request run for this PR')
    args = parser.parse_args()
    sha = subprocess.check_output(['git', 'rev-parse', '--verify', '--end-of-options',
                                   args.commit + '^{commit}'], text=True).strip()
    code, message = wait_for_ci(sha, args.pr)
    title = f"Mira CI {sha[:8]} " + ('passed', 'failed', 'watch interrupted')[code]
    print(title, message, sep='\n', flush=True)
    if shutil.which('notify-send'):
        subprocess.run(['notify-send', title, message], check=False)
    return code


if __name__ == '__main__':
    raise SystemExit(main())

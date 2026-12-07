"""External process termination; marker polling belongs to the CTest driver only."""

import argparse
import os
from pathlib import Path
import shutil
import signal
import subprocess
import tempfile
import time


STAGES = (
    "before_prepare", "after_prepare", "before_start", "after_start",
    "after_execute", "before_receipt", "after_receipt", "after_uncertain", "terminal",
)


def kill_at_boundary(probe, case, stage, mode):
    writer = subprocess.Popen(
        [str(probe), mode, str(case), stage],
        stdin=subprocess.PIPE,
    )
    try:
        ready = case / "kill-ready"
        deadline = time.monotonic() + 10
        while not ready.exists() or ready.read_bytes() != (stage + "\n").encode():
            if writer.poll() is not None:
                raise RuntimeError(f"{stage}: writer exited before handshake: {writer.returncode}")
            if time.monotonic() >= deadline:
                raise TimeoutError(f"{stage}: boundary handshake timed out")
            time.sleep(0.005)
        if writer.poll() is not None:
            raise RuntimeError(f"{stage}: writer did not hold the boundary")
        writer.kill()
        code = writer.wait(timeout=10)
        if os.name == "posix":
            if code != -signal.SIGKILL:
                raise RuntimeError(f"{stage}: expected SIGKILL, got {code}")
        elif code == 0:
            raise RuntimeError(f"{stage}: expected external termination")
    finally:
        if writer.poll() is None:
            writer.kill()
            writer.wait(timeout=10)
        writer.stdin.close()
    return code


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", required=True, type=Path)
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--stages", nargs="+", default=STAGES)
    parser.add_argument("--reopen-stages", nargs="+", default=())
    parser.add_argument("--second-kill-stages", nargs="+", default=())
    args = parser.parse_args()
    if not set(args.reopen_stages) <= set(args.stages):
        parser.error("--reopen-stages must be listed in --stages")
    if not set(args.second_kill_stages) <= set(args.stages):
        parser.error("--second-kill-stages must be listed in --stages")
    probe = args.probe.resolve(strict=True)
    root = args.root.resolve()
    root.mkdir(parents=True, exist_ok=True)
    # Each run owns a new directory; never recursively delete a supplied path.
    run = Path(tempfile.mkdtemp(prefix="external-kill-", dir=root))
    passed = False
    try:
        for stage in args.stages:
            if Path(stage).name != stage or stage in ("", ".", ".."):
                raise ValueError(f"invalid stage name: {stage!r}")
            case = run / stage
            code = kill_at_boundary(probe, case, stage, "write-kill")
            if stage in args.second_kill_stages:
                (case / "kill-ready").unlink()
                second = kill_at_boundary(probe, case, stage, "continue-kill")
                print(f"{stage}: post-switch termination {second}", flush=True)
            subprocess.run([str(probe), "verify", str(case), stage], check=True, timeout=10)
            if stage in args.reopen_stages:
                subprocess.run([str(probe), "verify-reopened", str(case), stage], check=True, timeout=10)
                print(f"{stage}: independent reopen checks passed", flush=True)
            print(f"{stage}: external termination {code}, independent recovery passed", flush=True)
        passed = True
    finally:
        if passed:
            shutil.rmtree(run)
        else:
            print(f"failure evidence preserved: {run}", flush=True)


if __name__ == "__main__":
    main()

"""Exercise the managed CLI over HTTP and reopen its real event store."""

from contextlib import closing
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
from threading import Thread
from wsgiref.simple_server import make_server


def main(binary):
    with tempfile.TemporaryDirectory() as state:
        for args in (["--managed-text"], ["--serve-commitments"], ["--inspect-file", "file"],
                     ["--forget-preference", "answer.style"], ["--forget-session-memory"],
                     ["--forget-session-memory", "1" * 32, "2" * 32]):
            old = subprocess.run([binary, state, *args], input=b"", capture_output=True, timeout=5)
            assert old.returncode == 2 and b"--message-ids" in old.stderr and not old.stdout, old
            assert not list(Path(state).iterdir()), args
    requests = []

    def model(environ, start_response):
        body = environ["wsgi.input"].read(int(environ["CONTENT_LENGTH"]))
        requests.append(json.loads(body))
        reading = not requests[-1].get("tools")
        clipped = reading and b"CLIP_READING" in body
        messages = requests[-1]["messages"]
        latest = next((item for item in reversed(messages) if item["role"] == "user" and
                       item["content"].startswith("Request: Answer the user message.\n")), None)
        message = {"role": "assistant", "content": "reading notes" if reading else "fixture answer"}
        finish = "length" if clipped else "stop"
        if (latest and "follow up later" in latest["content"] and
                not any(item["role"] == "tool" for item in messages)):
            arguments = dict(choice="accept", quote="fixture answer", after_seconds=3600, interval_seconds=0)
            if any("pending goals=1, active recurring plans=0" in (m.get("content") or "") for m in messages):
                arguments.update(choice="counter", after_seconds=0)
            message = {"role": "assistant", "content": None, "tool_calls": [{
                "id": "call-1", "type": "function",
                "function": {"name": "decide_follow_up", "arguments": json.dumps(arguments)},
            }]}
            finish = "tool_calls"
        response = json.dumps(
            {
                "id": "fixture-reply",
                "object": "chat.completion",
                "model": "fixture",
                "choices": [
                    {
                        "index": 0,
                        "message": message,
                        "finish_reason": finish,
                    }
                ],
                "usage": {"prompt_tokens": 9, "completion_tokens": 2, "total_tokens": 11},
            }
        ).encode()
        start_response("200 OK", [("Content-Type", "application/json")])
        return [response]

    with make_server("127.0.0.1", 0, model) as server, tempfile.TemporaryDirectory() as root:
        worker = Thread(target=server.serve_forever)
        worker.start()
        try:
            env = {key: value for key, value in os.environ.items() if not key.startswith("MIRA_MEMORY_")}
            env.update(
                MIRA_MEMORY_ENDPOINT_ORIGIN=f"http://127.0.0.1:{server.server_port}",
                MIRA_MEMORY_API_KEY="local",
                MIRA_MEMORY_MODEL="fixture",
            )
            state = Path(root)

            def run(text, *, expect_record_error=False):
                output = subprocess.run(
                    [binary, str(state), "--message-ids"],
                    input=text,
                    encoding="utf-8",
                    capture_output=True,
                    env=env,
                    timeout=20,
                    check=False,
                )
                diagnostics = [line for line in output.stderr.splitlines()
                               if not line.startswith(("commitment-dispatch ready", "conversation-index ",
                                                       "social-message ", "memory-record ",
                                                       "memory-use ", "memory-value "))
                               and not line.startswith("commitment-dispatch submitted=0 started=0 fulfilled=0 failures=0 continued=0 completed-occurrences=0")]
                if expect_record_error:
                    assert len(diagnostics) == 1 and diagnostics[0].startswith("memory record: "), diagnostics
                    diagnostics.clear()
                if output.returncode or diagnostics:
                    raise AssertionError(output.stderr)
                return output.stdout

            def episodes():
                with closing(sqlite3.connect(state / "memory.db")) as db:
                    return db.execute("""SELECT id, statement FROM memory_records
                                         WHERE scope_kind = 'session' AND kind = 'episode'
                                         ORDER BY recorded_at""").fetchall()

            assert run("inbound-1\tfirst message\ninbound-1\tfirst message\n") == "fixture answer\n"
            assert len(requests) == 1 and "first message" in json.dumps(requests[0]["messages"])
            episode, = episodes()
            assert "conversation answered" in episode[1], episode
            assert run("inbound-1\tfirst message\ninbound-2\tHow was the conversation answered?\n") == "fixture answer\n"
            assert len(requests) == 2 and "How was the conversation answered?" in json.dumps(requests[1]["messages"])
            assert len(episodes()) == 2
            assert episode[1] in json.dumps(requests[1]["messages"]), requests[1]["messages"]
            with closing(sqlite3.connect(state / "memory.db")) as db:
                uses = db.execute("SELECT count(*) FROM memory_use_requests WHERE record_id = ?",
                                  (episode[0],)).fetchone()
                assert uses == (1,), uses
                db.execute("""CREATE TRIGGER reject_episode BEFORE INSERT ON memory_records
                            WHEN NEW.kind = 'episode'
                            BEGIN SELECT RAISE(ABORT, 'fixture rejects episode'); END""")
                db.commit()

            assert run("inbound-3\tthird message\n", expect_record_error=True) == "fixture answer\n"
            assert len(episodes()) == 2 and len(requests) == 3
            assert run("inbound-3\tthird message\n") == ""
            assert len(episodes()) == 2 and len(requests) == 3

            # The framing and payload size must not change the capability set.
            def chat(directory, text, window, *, framed=False, output=16384):
                directory.mkdir(exist_ok=True)
                return subprocess.run(
                    [binary, str(directory)] + (["--message-ids"] if framed else []),
                    input=("id-1\t" if framed else "") + text + "\n", encoding="utf-8",
                    capture_output=True, timeout=20,
                    env=dict(env, MIRA_MEMORY_CONTEXT_TOKENS=str(window),
                             MIRA_MEMORY_MAX_OUTPUT_TOKENS=str(output)),
                )

            # A missing identity must not silently change the delivery key on restart.
            identity = state / "identity"
            first = chat(identity, "same message", 32000, framed=True)
            assert first.returncode == 0 and first.stdout == "fixture answer\n", first.stderr
            agent = (identity / "agent-id").read_text()
            assert agent.strip() != (identity / "principal").read_text().splitlines()[1]
            count = len(requests)
            replay = chat(identity, "same message", 32000, framed=True)
            assert replay.returncode == 0 and not replay.stdout and len(requests) == count, replay.stderr
            for name in ("agent-id", "principal"):
                path = identity / name
                saved = path.read_text()
                path.unlink()
                failed = chat(identity, "same message", 32000, framed=True)
                assert failed.returncode == 1 and "incomplete local identity" in failed.stderr, failed
                assert not path.exists() and not failed.stdout and len(requests) == count
                path.write_text(saved)

            # Delivery is durable even if the separate decision transaction rolls back.
            for fail in (True, False):
                directory = state / ("rollback" if fail else "committed")
                assert chat(directory, "hello", 32000).returncode == 0
                if fail:
                    with closing(sqlite3.connect(directory / "goals.db")) as db:
                        db.execute("""CREATE TRIGGER reject_decision BEFORE INSERT ON delegation_decisions
                                      BEGIN SELECT RAISE(ABORT, 'fixture'); END""")
                first = chat(directory, "follow up later", 32000, framed=True)
                assert first.returncode == 0 and first.stdout == "fixture answer\n", first.stderr
                assert ("commitment-record rejected" if fail else "commitment-record goal=") in first.stderr, first.stderr
                with closing(sqlite3.connect(directory / "goals.db")) as db:
                    if fail:
                        db.execute("DROP TRIGGER reject_decision")
                count = len(requests)
                replay = chat(directory, "follow up later", 32000, framed=True)
                assert replay.returncode == 0 and not replay.stdout and len(requests) == count, replay.stderr
                markers = [line for line in first.stderr.splitlines() if line.startswith("reconcile ")]
                assert len(markers) == int(fail), first.stderr
                assert markers == [line for line in replay.stderr.splitlines() if line.startswith("reconcile ")], replay.stderr
                with closing(sqlite3.connect(directory / "goals.db")) as db:
                    assert db.execute("SELECT count(*) FROM goals").fetchone() == (int(not fail),)
                    assert db.execute("SELECT count(*) FROM delegation_decisions").fetchone() == (int(not fail),)

            # The same request with a new input ID now sees the first obligation.
            # This controlled model counters only when it sees the workload summary.
            busy = chat(state / "committed", "follow up later", 32000)
            assert busy.returncode == 0 and "commitment-record counter" in busy.stderr, busy.stderr
            with closing(sqlite3.connect(state / "committed" / "goals.db")) as db:
                assert db.execute("SELECT choice, pending FROM delegation_decisions ORDER BY revision").fetchall() == [
                    (0, 0), (2, 1)]
                assert db.execute("SELECT count(*) FROM goals").fetchone() == (1,)

            expected_tools = requests[0]["tools"]
            assert len(expected_tools) == 7
            for size in (4096, 4097, 65537, 134000):
                directory = state / str(size)
                message = "a" * (size - 6) + "末尾"
                answer = chat(directory, message, 256000, framed=size == 4097)
                assert answer.returncode == 0 and answer.stdout == "fixture answer\n", answer.stderr
                assert "social-message event=" in answer.stderr and "memory-record " in answer.stderr, answer.stderr
                assert requests[-1]["tools"] == expected_tools
                assert message in requests[-1]["messages"][-1]["content"]
                again = chat(directory, "What did I say?", 256000)
                assert again.returncode == 0, again.stderr
                assert any(item["role"] == "user" and message in item["content"]
                           for item in requests[-1]["messages"][:-1]), size

            switched = chat(directory, "What was the last word?", 32000, output=512)
            assert switched.returncode == 0, switched.stderr
            assert requests[-1]["max_completion_tokens"] == 512
            assert requests[-1]["tools"] == expected_tools
            assert any(item["role"] == "user" and "[truncated]" in item["content"]
                       and "末尾" in item["content"] for item in requests[-1]["messages"])
            previous = "Please compare the next document to our previous plan."
            first = chat(state / "small", previous, 32000)
            assert first.returncode == 0, first.stderr
            count = len(requests)
            long_input = "前" * 100001 + "末尾"
            segmented = chat(state / "small", long_input, 32000)
            assert segmented.returncode == 0 and segmented.stdout == "fixture answer\n", segmented.stderr
            pages = requests[count:-1]
            assert len(pages) > 15 and all(not r.get("tools") for r in pages)
            contents = [page["messages"][-1]["content"] for page in pages]
            assert "".join(c.split("Next excerpt\n", 1)[1] for c in contents) == long_input
            assert all("reading notes" in c for c in contents[1:])
            assert not any(previous in m["content"] for page in pages for m in page["messages"])
            assert any(previous in m["content"] for m in requests[-1]["messages"][:-1])
            assert requests[-1]["tools"] == expected_tools
            assert "reading notes" in requests[-1]["messages"][-1]["content"]
            assert "social-message event=" in segmented.stderr and "memory-record " in segmented.stderr
            again = chat(state / "small", "What was the original text?", 512000)
            assert again.returncode == 0, again.stderr
            assert any(long_input in m["content"] for m in requests[-1]["messages"])

            count = len(requests)
            failed = chat(state / "incomplete", "a" * 20000 + "CLIP_READING" + "b" * 18000, 32000)
            assert failed.returncode and not failed.stdout and "incomplete reading response" in failed.stderr, failed.stderr
            assert len(requests) == count + 2 and not any(r.get("tools") for r in requests[count:])
            count = len(requests)
            too_small = chat(state / "tiny", "hello", 512)
            assert too_small.returncode and not too_small.stdout and len(requests) == count, too_small.stderr
            invalid = chat(state / "invalid", "hello", "12bad")
            assert invalid.returncode and "positive integers" in invalid.stderr and len(requests) == count
        finally:
            server.shutdown()
            worker.join()


if __name__ == "__main__":
    main(sys.argv[1])

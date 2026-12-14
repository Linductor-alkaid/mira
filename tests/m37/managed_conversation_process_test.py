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
    requests = []

    def model(environ, start_response):
        body = environ["wsgi.input"].read(int(environ["CONTENT_LENGTH"]))
        requests.append(json.loads(body))
        response = json.dumps(
            {
                "id": "fixture-reply",
                "object": "chat.completion",
                "model": "fixture",
                "choices": [
                    {
                        "index": 0,
                        "message": {"role": "assistant", "content": "fixture answer"},
                        "finish_reason": "stop",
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
                    [binary, str(state), "--managed-text"],
                    input=text,
                    text=True,
                    capture_output=True,
                    env=env,
                    timeout=20,
                    check=False,
                )
                diagnostics = [line for line in output.stderr.splitlines()
                               if not line.startswith(("commitment-dispatch ready session=", "conversation-index ",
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
        finally:
            server.shutdown()
            worker.join()


if __name__ == "__main__":
    main(sys.argv[1])

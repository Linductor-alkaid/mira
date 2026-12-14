"""Exercise the managed CLI over HTTP and reopen its real event store."""

import json
import os
from pathlib import Path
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

            def run(text):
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
                               if not line.startswith("commitment-dispatch ready session=")
                               and not line.startswith("commitment-dispatch submitted=0 started=0 fulfilled=0 failures=0 continued=0 completed-occurrences=0")]
                if output.returncode or diagnostics:
                    raise AssertionError(output.stderr)
                return output.stdout

            assert run("inbound-1\tfirst message\ninbound-1\tfirst message\n") == "fixture answer\n"
            assert len(requests) == 1 and "first message" in json.dumps(requests[0]["messages"])
            assert run("inbound-1\tfirst message\ninbound-2\tnext message\n") == "fixture answer\n"
            assert len(requests) == 2 and "next message" in json.dumps(requests[1]["messages"])
        finally:
            server.shutdown()
            worker.join()


if __name__ == "__main__":
    main(sys.argv[1])

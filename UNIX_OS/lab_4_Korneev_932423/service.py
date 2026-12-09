import json
import os
import re
import signal
import socket
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from redis import Redis
from redis.exceptions import RedisError, ResponseError


STREAM = "text:tasks"
GROUP = "text:workers"
RESULT_TTL = 3600
MAX_REQUEST_BYTES = 65536
TASK_PATH = re.compile(r"/tasks/([0-9]{1,20}-[0-9]{1,20})")

broker = Redis.from_url(
    os.environ.get("REDIS_URL", "redis://broker:6379/0"),
    decode_responses=True,
    socket_connect_timeout=3,
    socket_timeout=5,
)


class API(BaseHTTPRequestHandler):
    def send_json(self, status, data):
        body = json.dumps(data, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        if self.path != "/tasks":
            self.send_json(404, {"error": "unknown endpoint"})
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = 0
        if not 0 < length <= MAX_REQUEST_BYTES:
            self.send_json(413 if length > MAX_REQUEST_BYTES else 400,
                           {"error": "invalid request size"})
            return

        try:
            request = json.loads(self.rfile.read(length))
            text = request["text"]
            if not isinstance(text, str):
                raise TypeError
            text.encode("utf-8")
        except (ValueError, KeyError, TypeError):
            self.send_json(400, {"error": "expected a JSON object with a text string"})
            return

        try:
            task_id = broker.xadd(STREAM, {"text": text})
        except RedisError:
            self.send_json(503, {"error": "broker unavailable"})
            return
        self.send_json(202, {"id": task_id, "status": "queued"})

    def do_GET(self):
        match = TASK_PATH.fullmatch(self.path)
        if not match:
            self.send_json(404, {"error": "unknown endpoint"})
            return
        task_id = match[1]
        if any(int(part) >= 2**64 for part in task_id.split("-")):
            self.send_json(404, {"error": "unknown task"})
            return

        try:
            with broker.pipeline() as transaction:
                transaction.get(f"text:result:{task_id}")
                transaction.xrange(STREAM, task_id, task_id, count=1)
                result, queued = transaction.execute()
        except RedisError:
            self.send_json(503, {"error": "broker unavailable"})
            return

        if result is not None:
            self.send_json(200, json.loads(result))
        elif queued:
            self.send_json(200, {"id": task_id, "status": "pending"})
        else:
            self.send_json(404, {"error": "unknown task"})


def run_worker():
    try:
        broker.xgroup_create(STREAM, GROUP, id="0-0", mkstream=True)
    except ResponseError as error:
        if not str(error).startswith("BUSYGROUP "):
            raise

    worker = socket.gethostname()
    stopping = False

    def stop(_signal, _frame):
        nonlocal stopping
        stopping = True

    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    cursor = "0-0"

    while not stopping:
        cursor, entries, _ = broker.xautoclaim(
            STREAM, GROUP, worker, 30000, cursor, count=1
        )
        if not entries:
            streams = broker.xreadgroup(GROUP, worker, {STREAM: ">"}, count=1, block=1000)
            if not streams:
                continue
            entries = streams[0][1]

        for task_id, fields in entries:
            text = fields["text"]
            time.sleep(1)
            result = {
                "id": task_id,
                "status": "done",
                "worker": worker,
                "characters": len(text),
                "words": len(text.split()),
                "lines": len(text.splitlines()),
            }
            with broker.pipeline() as transaction:
                transaction.set(
                    f"text:result:{task_id}", json.dumps(result), ex=RESULT_TTL, nx=True
                )
                transaction.xack(STREAM, GROUP, task_id)
                transaction.xdel(STREAM, task_id)
                transaction.execute()
            print(f"{worker}: completed {task_id}")


if __name__ == "__main__":
    if sys.argv[1:] == ["api"]:
        with ThreadingHTTPServer(("0.0.0.0", 8080), API) as server:
            server.serve_forever()
    elif sys.argv[1:] == ["worker"]:
        run_worker()
    else:
        sys.exit("Usage: service.py api|worker")

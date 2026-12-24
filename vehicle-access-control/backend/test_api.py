"""End-to-end tests for the running server. Used by: make test"""
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request

PORT = "18080"
BASE = f"http://127.0.0.1:{PORT}"


def call(method, path, body=None):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(BASE + path, data=data, method=method)
    try:
        with urllib.request.urlopen(req, timeout=5) as res:
            return res.status, json.load(res)
    except urllib.error.HTTPError as err:
        return err.code, json.load(err)


def add(vehicle_id, vehicle_type):
    return call("POST", "/add-vehicle", {"vehicle_id": vehicle_id, "vehicle_type": vehicle_type})


server = subprocess.Popen([sys.argv[1]], env={**os.environ, "PORT": PORT}, stdout=subprocess.DEVNULL)
try:
    for _ in range(50):
        try:
            call("GET", "/queues")
            break
        except OSError:
            time.sleep(0.1)

    # A long queue comes back complete (fixed buffers used to cut it off).
    for i in range(200):
        assert add(f"LND-{i}", "Visitor")[0] == 200
    _, queues = call("GET", "/queues")
    assert [v["vehicle_id"] for v in queues["standard"]] == [f"LND-{i}" for i in range(200)]

    # Quotes and backslashes stay valid JSON.
    odd = 'A"B\\C'
    assert add(odd, "Police")[1]["vehicle_id"] == odd

    # Emergency first, then history shows newest first.
    first = call("POST", "/dequeue")[1]
    assert (first["vehicle_id"], first["source_queue"]) == (odd, "emergency")
    assert call("POST", "/dequeue")[1]["vehicle_id"] == "LND-0"
    history = call("GET", "/history")[1]["processed"]
    assert [v["vehicle_id"] for v in history] == ["LND-0", odd]

    # Bad requests.
    assert add("", "Staff")[0] == 400
    assert add("X" * 32, "Staff")[0] == 400
    assert add("X" * 31, "Staff")[0] == 200
    assert call("POST", "/add-vehicle", {"vehicle_id": "A"})[0] == 400
    assert call("GET", "/nope")[0] == 404
finally:
    server.terminate()

assert server.wait(timeout=5) == 0, "server should shut down cleanly"
print("All API tests passed")

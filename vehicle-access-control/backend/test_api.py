"""End-to-end tests for the running server. Used by: make test"""
import json
import os
import subprocess
import sys
import tempfile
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


folder = tempfile.mkdtemp()
static_dir = os.path.join(folder, "site")
os.mkdir(static_dir)
with open(os.path.join(static_dir, "index.html"), "w") as page:
    page.write("dashboard")
with open(os.path.join(folder, "secret.txt"), "w") as page:
    page.write("secret")

server = subprocess.Popen([sys.argv[1]], env={**os.environ, "PORT": PORT, "STATIC_DIR": static_dir}, stdout=subprocess.DEVNULL)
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

    # A full queue refuses new vehicles until one is processed.
    while add("FILL", "Visitor")[0] == 200:
        pass
    _, queues = call("GET", "/queues")
    assert len(queues["emergency"]) + len(queues["standard"]) == 500
    assert add("FILL", "Ambulance")[0] == 503
    call("POST", "/dequeue")
    assert add("AMB-1", "Ambulance")[0] == 200
    call("POST", "/dequeue")
    call("POST", "/dequeue")

    # The dashboard files are served, and nothing outside their folder is.
    assert b"dashboard" in urllib.request.urlopen(BASE + "/", timeout=5).read()
    for path in ("/../secret.txt", "/%2e%2e/secret.txt"):
        try:
            assert b"secret" not in urllib.request.urlopen(BASE + path, timeout=5).read()
        except urllib.error.HTTPError as err:
            assert err.code in (400, 403, 404)

    # Bad requests.
    assert add("", "Staff")[0] == 400
    assert add("X" * 32, "Staff")[0] == 400
    assert add("X" * 31, "Staff")[0] == 200
    assert call("POST", "/add-vehicle", {"vehicle_id": "A"})[0] == 400
    assert call("POST", "/nope")[0] == 404
finally:
    server.terminate()

assert server.wait(timeout=5) == 0, "server should shut down cleanly"
print("All API tests passed")

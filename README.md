# Vehicle Access Control

A gate console for a facility entrance. Vehicles join one of two queues as they arrive, and emergency vehicles are always let through first.

The backend is written in **C** with hand-built linked-list queues and a small HTTP API. The dashboard is **React**.

**Live demo:** https://vehicle-access-control-0c78.onrender.com (the first visit after a quiet spell can take about a minute)

![Gate console dashboard](docs/screenshot.png)

## How it works

- Ambulances, fire trucks and police go to the **emergency** queue. Staff, visitors and deliveries go to the **standard** queue.
- Processing a vehicle always empties the emergency queue first. Within each queue it is first come, first served.
- The last 50 admitted vehicles are kept as history. Older ones are freed, so memory stays bounded.
- If the C server is not running, the dashboard switches to a local demo mode with the same rules.

```
React dashboard  --HTTP/JSON-->  C server (Mongoose)  -->  linked-list queues
```

## API

| Method | Path | What it does |
|---|---|---|
| POST | `/add-vehicle` | Queue a vehicle: `{"vehicle_id": "LND-224-XA", "vehicle_type": "Staff"}` |
| POST | `/dequeue` | Admit the next vehicle |
| GET | `/queues` | Both waiting queues |
| GET | `/history` | Last 50 admitted vehicles, newest first |

## Running it

You need GCC, Make and Node.js 20.19 or newer.

```bash
# Terminal 1: backend on port 8080 (set PORT to change it)
cd vehicle-access-control/backend
make
./gate_server

# Terminal 2: dashboard
cd vehicle-access-control/frontend
npm install
npm run dev
```

On Windows without Make, build with MinGW and link Winsock:

```bash
gcc -std=c11 -D_GNU_SOURCE -o gate_server server.c queue.c mongoose.c -lws2_32
```

The server can also serve the built dashboard itself: set `STATIC_DIR` to the `dist` folder. The `Dockerfile` does this, and
`render.yaml` deploys it to Render as one free service.

To use a backend on another address, set `VITE_API_BASE` before building the dashboard.

## Tests

```bash
cd vehicle-access-control/backend
make test
```

This runs unit tests on the queue logic in C, then end-to-end tests against a running server (needs Python 3).

## Limitations

- Queues live in memory and are lost when the server stops.
- There is no login, so it is not ready for a real gate. Everyone on the live demo shares the same queues.
- It is software only: no barrier or number-plate camera is connected.

## Credits

HTTP and JSON handling use [Mongoose](https://github.com/cesanta/mongoose) by Cesanta, which has its own licence (see the header of `mongoose.c`).

import { useState, useEffect, useCallback, useRef } from "react";
import {
  Siren,
  Car,
  Plus,
  WifiOff,
  Clock3,
  CheckCircle2,
  ChevronRight,
  History,
  Flame,
  ShieldAlert,
  Briefcase,
  UserRound,
  Package,
} from "lucide-react";

// ---------------------------------------------------------------------------
// Config — point this at the C server (see server.c). If it can't be
// reached, the console falls back to local simulation so the UI still works
// while you're wiring the backend up.
// ---------------------------------------------------------------------------
const API_BASE = import.meta.env.VITE_API_BASE ?? "http://localhost:8080";
const MAX_ID_LENGTH = 31; // matches MAX_ID_LEN in backend/queue.h
const EMERGENCY_TYPES = ["Ambulance", "Fire Truck", "Police"];
const VEHICLE_TYPES = ["Ambulance", "Fire Truck", "Police", "Staff", "Visitor", "Delivery"];

// One glyph per vehicle type, reused everywhere a vehicle is shown —
// the form preview, queue tickets, and the history log all read from this
// same map so a new type only needs to be added in one place.
const VEHICLE_TYPE_ICONS = {
  Ambulance: Siren,
  "Fire Truck": Flame,
  Police: ShieldAlert,
  Staff: Briefcase,
  Visitor: UserRound,
  Delivery: Package,
};

function iconForType(vehicleType) {
  return VEHICLE_TYPE_ICONS[vehicleType] ?? Car;
}

// ---------------------------------------------------------------------------
// A drawn car — small side-profile silhouette, not a line icon. Emergency
// types get a two-tone flashing light bar on the roof (the two rects use
// Tailwind's built-in pulse animation, offset with a delay class so they
// alternate rather than fade together).
// ---------------------------------------------------------------------------
function VehicleSilhouette({ type, className }) {
  const emergency = EMERGENCY_TYPES.includes(type);
  return (
    <svg viewBox="0 0 64 32" className={className} fill="none" xmlns="http://www.w3.org/2000/svg">
      <rect x="4" y="16" width="56" height="10" rx="3" fill="currentColor" />
      <path d="M16 16 L20 6 L40 6 L46 16 Z" fill="currentColor" />
      <path d="M21 9 L24 14 L36 14 L39 9 Z" fill="#020617" opacity="0.55" />
      <circle cx="16" cy="27" r="5" fill="#0f172a" />
      <circle cx="16" cy="27" r="2" fill="#64748b" />
      <circle cx="48" cy="27" r="5" fill="#0f172a" />
      <circle cx="48" cy="27" r="2" fill="#64748b" />
      {emergency && (
        <>
          <rect x="25" y="2" width="6" height="3.5" rx="1" fill="#ef4444" className="animate-pulse" />
          <rect x="33" y="2" width="6" height="3.5" rx="1" fill="#3b82f6" className="animate-pulse delay-500" />
        </>
      )}
    </svg>
  );
}

// Keyframes for the drive-through lane below. Defined once, injected as
// plain CSS — no animation library needed, works in any React/Vite setup.
const DRIVE_THROUGH_STYLE = `
@keyframes vac-drive-through {
  0%   { transform: translateX(-56px) translateY(0); opacity: 0; }
  12%  { opacity: 1; }
  50%  { transform: translateX(140px) translateY(-2px); }
  88%  { opacity: 1; }
  100% { transform: translateX(340px) translateY(0); opacity: 0; }
}
`;

// The lane the barrier opens onto. Idle, it's just a dashed road marking.
// When a vehicle is processed, its silhouette actually drives across it —
// this is what makes "Process next" feel like something physical happened,
// not just a list re-rendering.
function DriveThroughLane({ processingVehicle }) {
  const isEmergency = processingVehicle && EMERGENCY_TYPES.includes(processingVehicle.vehicleType);
  return (
    <div className="relative h-14 w-full overflow-hidden rounded-lg border border-slate-800 bg-slate-950/50">
      <style>{DRIVE_THROUGH_STYLE}</style>
      <div className="absolute inset-x-3 top-1/2 border-t-2 border-dashed border-slate-800" />
      {processingVehicle && (
        <div
          key={processingVehicle.key}
          className={`absolute top-1/2 -mt-4 ${isEmergency ? "text-amber-400" : "text-cyan-400"}`}
          style={{ animation: "vac-drive-through 1.1s ease-in-out forwards" }}
        >
          <VehicleSilhouette type={processingVehicle.vehicleType} className="h-8 w-16" />
        </div>
      )}
      {!processingVehicle && (
        <p className="absolute inset-0 flex items-center justify-center text-[10px] uppercase tracking-widest text-slate-700">
          Lane clear
        </p>
      )}
    </div>
  );
}

function classifyPriority(vehicleType) {
  return EMERGENCY_TYPES.includes(vehicleType) ? "emergency" : "standard";
}

function makeLocalVehicle(vehicleId, vehicleType) {
  return {
    id: `${vehicleId}-${Date.now()}`,
    vehicleId,
    vehicleType,
    queuedAt: Date.now(),
  };
}

function formatClockTime(timestamp) {
  return new Date(timestamp).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" });
}

function useElapsedSeconds(timestamp) {
  const [now, setNow] = useState(Date.now());
  useEffect(() => {
    const t = setInterval(() => setNow(Date.now()), 1000);
    return () => clearInterval(t);
  }, []);
  return Math.max(0, Math.floor((now - timestamp) / 1000));
}

// ---------------------------------------------------------------------------
// Barrier — the gate's physical state. Signature element: it lifts when a
// vehicle is processed and settles back down, echoing what the backend just
// did to the queue.
// ---------------------------------------------------------------------------
function BarrierIndicator({ raised, lastAction }) {
  return (
    <div
      className={`flex items-center gap-4 rounded-lg border bg-slate-900/60 px-4 py-3 transition-colors duration-500 ${
        raised ? "border-amber-500/50" : "border-slate-700"
      }`}
    >
      <div className="relative h-10 w-14 shrink-0">
        <div className="absolute bottom-0 left-1 h-10 w-1 rounded-full bg-slate-600" />
        <div className="absolute bottom-0 right-1 h-10 w-1 rounded-full bg-slate-600" />
        <div
          className={`absolute bottom-9 left-0 h-1.5 w-14 origin-left rounded-full bg-gradient-to-r from-amber-400 via-amber-400 to-slate-200 transition-transform duration-500 ease-out ${
            raised ? "-rotate-45 shadow-lg shadow-amber-500/50" : "rotate-0"
          }`}
        />
      </div>
      <div className="min-w-0">
        <p className="text-[10px] font-semibold uppercase tracking-widest text-slate-500">
          Gate status
        </p>
        <p
          className={`truncate font-mono text-sm transition-colors duration-500 ${
            raised ? "text-amber-300" : "text-slate-200"
          }`}
        >
          {lastAction ?? "Idle — awaiting next vehicle"}
        </p>
      </div>
    </div>
  );
}

// ---------------------------------------------------------------------------
// Add Vehicle form
// ---------------------------------------------------------------------------
function AddVehicleForm({ onAdd, disabled }) {
  const [vehicleId, setVehicleId] = useState("");
  const [vehicleType, setVehicleType] = useState(VEHICLE_TYPES[3]); // "Staff"
  const PreviewIcon = iconForType(vehicleType);
  const isEmergency = classifyPriority(vehicleType) === "emergency";

  const submit = () => {
    const trimmed = vehicleId.trim();
    if (!trimmed) return;
    onAdd(trimmed, vehicleType);
    setVehicleId("");
  };

  return (
    <div className="rounded-xl border border-slate-700 bg-slate-900/60 p-5">
      <p className="text-[10px] font-semibold uppercase tracking-widest text-slate-500">
        Register arrival
      </p>
      <h2 className="mt-1 text-lg font-semibold text-slate-100">Add vehicle</h2>

      <div className="mt-4 grid grid-cols-1 gap-3 sm:grid-cols-[auto_1fr_1fr_auto] sm:items-end">
        <div
          className={`hidden h-10 w-10 shrink-0 items-center justify-center rounded-md border transition-colors duration-300 sm:flex ${
            isEmergency
              ? "border-amber-500/40 bg-amber-500/10 text-amber-300"
              : "border-cyan-500/30 bg-cyan-500/10 text-cyan-300"
          }`}
        >
          <PreviewIcon className={`h-5 w-5 ${isEmergency ? "animate-pulse" : ""}`} />
        </div>

        <div>
          <label className="mb-1 block text-xs text-slate-400" htmlFor="vehicle-id">
            Vehicle ID
          </label>
          <input
            id="vehicle-id"
            maxLength={MAX_ID_LENGTH}
            value={vehicleId}
            onChange={(e) => setVehicleId(e.target.value)}
            onKeyDown={(e) => e.key === "Enter" && submit()}
            placeholder="LND-224-XA"
            className="w-full rounded-md border border-slate-600 bg-slate-950 px-3 py-2 font-mono text-sm text-slate-100 placeholder-slate-600 outline-none focus:border-cyan-400 focus:ring-1 focus:ring-cyan-400"
          />
        </div>

        <div>
          <label className="mb-1 block text-xs text-slate-400" htmlFor="vehicle-type">
            Vehicle Type
          </label>
          <select
            id="vehicle-type"
            value={vehicleType}
            onChange={(e) => setVehicleType(e.target.value)}
            className="w-full rounded-md border border-slate-600 bg-slate-950 px-3 py-2 text-sm text-slate-100 outline-none focus:border-cyan-400 focus:ring-1 focus:ring-cyan-400"
          >
            {VEHICLE_TYPES.map((t) => (
              <option key={t} value={t}>
                {t}
              </option>
            ))}
          </select>
        </div>

        <div className="flex items-end">
          <button
            onClick={submit}
            disabled={disabled || !vehicleId.trim()}
            className="flex w-full items-center justify-center gap-1.5 rounded-md bg-cyan-500 px-4 py-2 text-sm font-semibold text-slate-950 transition-colors hover:bg-cyan-400 disabled:cursor-not-allowed disabled:bg-slate-700 disabled:text-slate-500 sm:w-auto"
          >
            <Plus className="h-4 w-4" />
            Add
          </button>
        </div>
      </div>
      <p className="mt-3 text-xs text-slate-500">
        Ambulance, Fire Truck, and Police entries route to the Emergency queue automatically.
      </p>
    </div>
  );
}

// ---------------------------------------------------------------------------
// A single queued vehicle, ticket-stub styled
// ---------------------------------------------------------------------------
function VehicleTicket({ vehicle, position, accent }) {
  const elapsed = useElapsedSeconds(vehicle.queuedAt);
  const [mounted, setMounted] = useState(false);
  const Icon = iconForType(vehicle.vehicleType);

  // Entrance animation: render collapsed/faded on mount, then flip a class
  // one tick later so the transition actually plays instead of snapping in.
  useEffect(() => {
    const t = setTimeout(() => setMounted(true), 10);
    return () => clearTimeout(t);
  }, []);

  const accentMap = {
    amber: "border-l-amber-400 text-amber-300",
    cyan: "border-l-cyan-400 text-cyan-300",
  };
  const iconBgMap = {
    amber: "bg-amber-500/10 text-amber-300",
    cyan: "bg-cyan-500/10 text-cyan-300",
  };

  return (
    <li
      className={`flex items-center justify-between gap-3 rounded-md border border-slate-700 border-l-4 bg-slate-950/60 px-3 py-2.5 transition-all duration-300 ease-out hover:scale-[1.02] hover:border-slate-600 ${
        accentMap[accent]
      } ${mounted ? "translate-x-0 opacity-100" : "-translate-x-2 opacity-0"}`}
    >
      <div className="flex min-w-0 items-center gap-2.5">
        <div className={`flex h-8 w-8 shrink-0 items-center justify-center rounded-md ${iconBgMap[accent]}`}>
          <Icon className={`h-4 w-4 ${accent === "amber" ? "animate-pulse" : ""}`} />
        </div>
        <div className="min-w-0">
          <div className="flex items-center gap-2">
            <span className="font-mono text-sm font-semibold text-slate-100">
              {vehicle.vehicleId}
            </span>
            <span className="rounded bg-slate-800 px-1.5 py-0.5 text-[10px] uppercase tracking-wide text-slate-400">
              {vehicle.vehicleType}
            </span>
          </div>
          <div className="mt-1 flex items-center gap-1 text-[11px] text-slate-500">
            <Clock3 className="h-3 w-3" />
            waiting {elapsed}s
          </div>
        </div>
      </div>
      <span className="shrink-0 font-mono text-xs text-slate-500">#{position}</span>
    </li>
  );
}

// ---------------------------------------------------------------------------
// Queue column
// ---------------------------------------------------------------------------
function QueueColumn({ title, subtitle, icon, vehicles, accent, tone }) {
  const toneMap = {
    amber: "border-amber-500/40 bg-amber-500/5",
    cyan: "border-cyan-500/30 bg-cyan-500/5",
  };

  return (
    <div className={`flex flex-col rounded-xl border p-5 ${toneMap[tone]}`}>
      <div className="flex items-center justify-between">
        <div className="flex items-center gap-2">
          {icon}
          <div>
            <h3 className="text-sm font-semibold text-slate-100">{title}</h3>
            <p className="text-[11px] text-slate-500">{subtitle}</p>
          </div>
        </div>
        <span className="rounded-full bg-slate-900 px-2.5 py-1 font-mono text-xs text-slate-300">
          {vehicles.length}
        </span>
      </div>

      <ul className="mt-4 flex flex-col gap-2">
        {vehicles.length === 0 && (
          <li className="rounded-md border border-dashed border-slate-700 px-3 py-4 text-center text-xs text-slate-600">
            Queue empty
          </li>
        )}
        {vehicles.map((v, i) => (
          <VehicleTicket key={v.id} vehicle={v} position={i + 1} accent={accent} />
        ))}
      </ul>
    </div>
  );
}

// ---------------------------------------------------------------------------
// History — vehicles already let through, newest first
// ---------------------------------------------------------------------------
function HistoryPanel({ entries }) {
  const badgeMap = {
    emergency: "bg-amber-500/10 text-amber-300 border-amber-500/30",
    standard: "bg-cyan-500/10 text-cyan-300 border-cyan-500/30",
  };

  return (
    <div className="rounded-xl border border-slate-700 bg-slate-900/60 p-5">
      <div className="flex items-center gap-2">
        <History className="h-4 w-4 text-slate-500" />
        <div>
          <h3 className="text-sm font-semibold text-slate-100">Processed history</h3>
          <p className="text-[11px] text-slate-500">Last {entries.length} vehicles admitted, newest first</p>
        </div>
      </div>

      <ul className="mt-4 flex max-h-64 flex-col gap-1.5 overflow-y-auto pr-1">
        {entries.length === 0 && (
          <li className="rounded-md border border-dashed border-slate-700 px-3 py-4 text-center text-xs text-slate-600">
            Nothing processed yet
          </li>
        )}
        {entries.map((e) => {
          const EntryIcon = iconForType(e.vehicleType);
          return (
            <li
              key={e.id}
              className="flex items-center justify-between gap-3 rounded-md border border-slate-800 bg-slate-950/40 px-3 py-2 transition-colors hover:border-slate-700"
            >
              <div className="flex min-w-0 items-center gap-2">
                <EntryIcon className="h-3.5 w-3.5 shrink-0 text-slate-500" />
                <span className="truncate font-mono text-sm text-slate-200">{e.vehicleId}</span>
                <span
                  className={`shrink-0 rounded border px-1.5 py-0.5 text-[10px] uppercase tracking-wide ${badgeMap[e.sourceQueue] ?? badgeMap.standard}`}
                >
                  {e.sourceQueue}
                </span>
              </div>
              <span className="shrink-0 font-mono text-[11px] text-slate-500">
                {formatClockTime(e.processedAt)}
              </span>
            </li>
          );
        })}
      </ul>
    </div>
  );
}

// ---------------------------------------------------------------------------
// App
// ---------------------------------------------------------------------------
export default function App() {
  const [emergencyQueue, setEmergencyQueue] = useState([]);
  const [standardQueue, setStandardQueue] = useState([]);
  const [processedLog, setProcessedLog] = useState([]);
  const [connected, setConnected] = useState(null); // null = unknown, true/false once checked
  const [lastAction, setLastAction] = useState(null);
  const [barrierRaised, setBarrierRaised] = useState(false);
  const [justProcessed, setJustProcessed] = useState(false);
  const [processingVehicle, setProcessingVehicle] = useState(null);
  const barrierTimeout = useRef(null);
  const flashTimeout = useRef(null);
  const driveTimeout = useRef(null);

  // -- Backend sync -----------------------------------------------------
  const syncFromServer = useCallback(async () => {
    try {
      const res = await fetch(`${API_BASE}/queues`);
      if (!res.ok) throw new Error("bad response");
      const data = await res.json();
      setEmergencyQueue(
        (data.emergency ?? []).map((v) => ({
          id: `${v.vehicle_id}-${v.timestamp}`,
          vehicleId: v.vehicle_id,
          vehicleType: v.vehicle_type,
          queuedAt: v.timestamp * 1000,
        }))
      );
      setStandardQueue(
        (data.standard ?? []).map((v) => ({
          id: `${v.vehicle_id}-${v.timestamp}`,
          vehicleId: v.vehicle_id,
          vehicleType: v.vehicle_type,
          queuedAt: v.timestamp * 1000,
        }))
      );
      setConnected(true);

      const historyRes = await fetch(`${API_BASE}/history`);
      if (historyRes.ok) {
        const historyData = await historyRes.json();
        setProcessedLog(
          (historyData.processed ?? []).map((v) => ({
            id: `${v.vehicle_id}-${v.processed_at}`,
            vehicleId: v.vehicle_id,
            vehicleType: v.vehicle_type,
            sourceQueue: v.source_queue,
            processedAt: v.processed_at * 1000,
          }))
        );
      }
    } catch {
      setConnected(false); // no C server reachable — stay in local demo mode
    }
  }, []);

  useEffect(() => {
    syncFromServer();
  }, [syncFromServer]);

  const pulseBarrier = (label) => {
    setLastAction(label);
    setBarrierRaised(true);
    clearTimeout(barrierTimeout.current);
    barrierTimeout.current = setTimeout(() => setBarrierRaised(false), 1200);
  };

  const flashProcessed = () => {
    setJustProcessed(true);
    clearTimeout(flashTimeout.current);
    flashTimeout.current = setTimeout(() => setJustProcessed(false), 500);
  };

  const driveThrough = (vehicleType) => {
    setProcessingVehicle({ key: Date.now(), vehicleType });
    clearTimeout(driveTimeout.current);
    driveTimeout.current = setTimeout(() => setProcessingVehicle(null), 1100);
  };

  // -- Add vehicle --------------------------------------------------------
  const addVehicle = async (vehicleId, vehicleType) => {
    if (connected) {
      try {
        const res = await fetch(`${API_BASE}/add-vehicle`, {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ vehicle_id: vehicleId, vehicle_type: vehicleType }),
        });
        if (!res.ok) {
          // The server answered but refused, so show why instead of going offline
          const { error } = await res.json();
          setLastAction(error);
          return;
        }
        await syncFromServer();
        pulseBarrier(`Queued ${vehicleId}`);
        return;
      } catch {
        setConnected(false); // fall through to local mode below
      }
    }
    // Local demo mode — mirrors the C classification logic client-side
    const vehicle = makeLocalVehicle(vehicleId, vehicleType);
    if (classifyPriority(vehicleType) === "emergency") {
      setEmergencyQueue((q) => [...q, vehicle]);
    } else {
      setStandardQueue((q) => [...q, vehicle]);
    }
    pulseBarrier(`Queued ${vehicleId}`);
  };

  // -- Process next (dequeue) ---------------------------------------------
  const processNext = async () => {
    if (connected) {
      try {
        const res = await fetch(`${API_BASE}/dequeue`, { method: "POST" });
        if (!res.ok) throw new Error("dequeue failed");
        const data = await res.json();
        await syncFromServer();
        if (data.vehicle_id) {
          flashProcessed();
          driveThrough(data.vehicle_type);
        }
        pulseBarrier(
          data.vehicle_id ? `Admitted ${data.vehicle_id} (${data.source_queue})` : "Both queues empty"
        );
        return;
      } catch {
        setConnected(false);
      }
    }
    // Local demo mode — emergency queue always drains first
    const logProcessed = (vehicle, sourceQueue) => {
      setProcessedLog((log) =>
        [
          { id: `${vehicle.id}-${Date.now()}`, vehicleId: vehicle.vehicleId, vehicleType: vehicle.vehicleType, sourceQueue, processedAt: Date.now() },
          ...log,
        ].slice(0, 50)
      );
    };

    if (emergencyQueue.length > 0) {
      const [next, ...rest] = emergencyQueue;
      setEmergencyQueue(rest);
      logProcessed(next, "emergency");
      flashProcessed();
      driveThrough(next.vehicleType);
      pulseBarrier(`Admitted ${next.vehicleId} (emergency)`);
    } else if (standardQueue.length > 0) {
      const [next, ...rest] = standardQueue;
      setStandardQueue(rest);
      logProcessed(next, "standard");
      flashProcessed();
      driveThrough(next.vehicleType);
      pulseBarrier(`Admitted ${next.vehicleId} (standard)`);
    } else {
      pulseBarrier("Both queues empty");
    }
  };

  const totalWaiting = emergencyQueue.length + standardQueue.length;

  return (
    <div className="min-h-full w-full bg-slate-950 p-4 sm:p-8">
      <div className="mx-auto max-w-4xl">
        {/* Header */}
        <div className="mb-6 flex flex-wrap items-center justify-between gap-3">
          <div>
            <p className="text-[10px] font-semibold uppercase tracking-widest text-cyan-400">
              Gate console
            </p>
            <h1 className="text-2xl font-bold text-slate-100">Facility Access Control</h1>
          </div>
          <div
            className={`flex items-center gap-1.5 rounded-full border px-3 py-1 text-xs font-medium ${
              connected
                ? "border-emerald-500/40 bg-emerald-500/10 text-emerald-300"
                : "border-slate-600 bg-slate-800 text-slate-400"
            }`}
          >
            {connected ? (
              <span className="relative flex h-2 w-2">
                <span className="absolute inline-flex h-full w-full animate-ping rounded-full bg-emerald-400 opacity-75" />
                <span className="relative inline-flex h-2 w-2 rounded-full bg-emerald-400" />
              </span>
            ) : (
              <WifiOff className="h-3.5 w-3.5" />
            )}
            {connected ? "Connected to C backend" : "Demo mode — backend not reachable"}
          </div>
        </div>

        <div className="mb-6">
          <BarrierIndicator raised={barrierRaised} lastAction={lastAction} />
        </div>

        <div className="mb-6">
          <DriveThroughLane processingVehicle={processingVehicle} />
        </div>

        <div className="mb-6">
          <AddVehicleForm onAdd={addVehicle} />
        </div>

        <div className="grid grid-cols-1 gap-4 md:grid-cols-2">
          <QueueColumn
            title="Emergency queue"
            subtitle="Ambulance · Fire · Police"
            icon={<Siren className={`h-4 w-4 text-amber-400 ${emergencyQueue.length > 0 ? "animate-pulse" : ""}`} />}
            vehicles={emergencyQueue}
            accent="amber"
            tone="amber"
          />
          <QueueColumn
            title="Standard queue"
            subtitle="Staff · Visitor · Delivery"
            icon={<Car className="h-4 w-4 text-cyan-400" />}
            vehicles={standardQueue}
            accent="cyan"
            tone="cyan"
          />
        </div>

        <div className="mt-6 flex flex-wrap items-center justify-between gap-3 rounded-xl border border-slate-700 bg-slate-900/60 p-5">
          <div className="flex items-center gap-2 text-sm text-slate-400">
            <CheckCircle2 className="h-4 w-4 text-slate-500" />
            {totalWaiting} vehicle{totalWaiting === 1 ? "" : "s"} waiting across both queues
          </div>
          <button
            onClick={processNext}
            disabled={totalWaiting === 0}
            className={`flex items-center gap-1.5 rounded-md px-5 py-2.5 text-sm font-semibold text-slate-950 transition-colors duration-200 disabled:cursor-not-allowed disabled:bg-slate-700 disabled:text-slate-500 ${
              justProcessed ? "bg-emerald-400" : "bg-amber-400 hover:bg-amber-300"
            }`}
          >
            {justProcessed ? "Admitted" : "Process next"}
            <ChevronRight className="h-4 w-4" />
          </button>
        </div>

        <div className="mt-6">
          <HistoryPanel entries={processedLog} />
        </div>
      </div>
    </div>
  );
}

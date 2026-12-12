// Typed access to the mock control center's query API (same origin).

export interface Attributes {
  ripeness_score?: number;
  detection_confidence?: number;
  damage_detected?: boolean;
  variety?: string;
  [key: string]: unknown;
}

export interface HarvestEvent {
  id: number;
  device_id: string;
  record_id: string;
  harvest_event_id: string;
  camera_id: string;
  apple_id: string;
  decision_id: string | null;
  decision: "PICK" | "SKIP" | "UNKNOWN";
  decision_reason_code: string | null;
  policy_deviation: boolean;
  policy_version: string;
  occurred_at: string;
  watch_received_at: string;
  ingested_at: string;
  watch_clock_valid: boolean;
  confirmation_confidence: number;
  session_id: string | null;
  reporting_day: string;
  batch_id: string;
  attributes: Attributes;
}

export interface DeviceHeartbeat {
  device_id: string;
  sent_at: string;
  hardware_model?: string;
  firmware_version?: string;
  watch_clock_valid?: boolean;
  policy_version?: string;
  storage_ok?: boolean;
  camera: { status: string; camera_id?: string; last_seen_at?: string };
  sync: { pending?: number; rejected?: number; last_success_at?: string };
  totals: { reporting_day?: string; today?: number; session?: number; lifetime?: number; today_policy_deviations?: number };
  session: { session_id?: string; active?: boolean; started_at?: string; pick_decisions?: number; skip_decisions?: number };
  battery: { available: boolean; percent?: number; simulated?: boolean };
  current_decision: { decision_id: string; apple_id: string; decision: string; reason_code: string } | null;
}

export interface Device {
  device_id: string;
  first_seen_at: string;
  last_heartbeat_at: string | null;
  last_batch_at: string | null;
  last_client_ip: string | null;
  heartbeat: DeviceHeartbeat | null;
  records_received: number;
  policy_deviations: number;
}

export interface Summary {
  generated_at: string;
  total_confirmed: number;
  total_policy_deviations: number;
  today: { reporting_day: string; confirmed: number; policy_deviations: number };
  by_decision: Record<string, number>;
  by_device: { device_id: string; total: number; today: number }[];
  sessions: {
    device_id: string;
    session_id: string | null;
    picked: number;
    deviations: number;
    first_pick_at: string;
    last_pick_at: string;
  }[];
  batches: { received: number; duplicate_records: number; rejected_records: number };
}

export interface RequestLogEntry {
  id: number;
  at: string;
  method: string;
  path: string;
  status: number;
  device_id: string | null;
  client_ip: string | null;
  duration_ms: number | null;
  summary: string | null;
}

export interface Health {
  status: string;
  version: string;
  time: string;
  auth_required: boolean;
  outage_simulation: boolean;
}

export interface Outage {
  enabled: boolean;
  since: string | null;
}

async function get<T>(path: string): Promise<T> {
  const r = await fetch(path, { cache: "no-store" });
  if (!r.ok) throw new Error(`${path}: HTTP ${r.status}`);
  return (await r.json()) as T;
}

export const api = {
  health: () => get<Health>("/health"),
  summary: () => get<Summary>("/api/v1/harvest/summary"),
  devices: () => get<{ server_time: string; devices: Device[] }>("/api/v1/devices"),
  events: (limit = 50) => get<{ events: HarvestEvent[] }>(`/api/v1/harvest/events?limit=${limit}`),
  requests: (limit = 40) => get<{ requests: RequestLogEntry[] }>(`/api/v1/requests?limit=${limit}`),
  outage: () => get<Outage>("/admin/outage"),
  setOutage: async (enabled: boolean): Promise<Outage> => {
    const r = await fetch("/admin/outage", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ enabled }),
    });
    if (!r.ok) throw new Error(`outage switch: HTTP ${r.status}`);
    return (await r.json()) as Outage;
  },
};

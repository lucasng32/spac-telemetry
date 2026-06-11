"""
Endpoint simulation model mirroring endpoint HLS hardware behavior.

Models the throttle_module behavior:
  - Per-connection throttle factor
  - Multiplicative decrease on ECN receipt
  - Additive increase on recovery interval
  - Configurable ECN response delay (0 = hardware, >0 = software)

The ECN response delay models the software control loop latency:
  - 0 ns: hardware ECN — throttle_module reacts immediately
  - 100 µs: software ECN — OS/driver delay before throttle takes effect
"""

from dataclasses import dataclass
from typing import Dict, Optional


@dataclass
class EndpointConnectionState:
    throttle_factor: float = 1.0
    last_ecn_time_ns: float = 0.0
    last_increase_time_ns: float = 0.0
    ecn_received: int = 0
    packets_sent: int = 0
    packets_received: int = 0
    pending_decrease_time_ns: Optional[float] = None


class EndpointModel:
    """Simulated endpoint hardware module chain."""

    def __init__(self, num_connections: int = 16):
        self.connections: Dict[int, EndpointConnectionState] = {}
        self.num_connections = num_connections
        self.rx_latency_ns: float = 15.0
        self.tx_latency_ns: float = 10.0
        self.throttle_decrease_factor: float = 0.5
        self.throttle_increase_step: float = 0.0625
        self.recovery_interval_ns: float = 5000.0
        self.ecn_response_delay_ns: float = 0.0
        self._last_update_time_ns: float = 0.0

    def _ensure_conn(self, conn_id: int) -> EndpointConnectionState:
        if conn_id not in self.connections:
            self.connections[conn_id] = EndpointConnectionState()
        return self.connections[conn_id]

    def on_packet_received(self, conn_id: int, ecn_flagged: bool,
                           current_time_ns: float):
        conn = self._ensure_conn(conn_id)
        conn.packets_received += 1

        if ecn_flagged:
            if self.ecn_response_delay_ns <= 0.0:
                self._apply_decrease(conn, current_time_ns)
            elif conn.pending_decrease_time_ns is None:
                conn.pending_decrease_time_ns = (current_time_ns
                                                  + self.ecn_response_delay_ns)

        self._check_pending(conn, current_time_ns)

    def _apply_decrease(self, conn: EndpointConnectionState, time_ns: float):
        conn.throttle_factor *= self.throttle_decrease_factor
        if conn.throttle_factor < 0.01:
            conn.throttle_factor = 0.01
        conn.last_ecn_time_ns = time_ns
        conn.ecn_received += 1
        conn.pending_decrease_time_ns = None

    def _check_pending(self, conn: EndpointConnectionState,
                       current_time_ns: float):
        if (conn.pending_decrease_time_ns is not None
                and current_time_ns >= conn.pending_decrease_time_ns):
            self._apply_decrease(conn, current_time_ns)
        else:
            elapsed = current_time_ns - conn.last_ecn_time_ns
            if elapsed >= self.recovery_interval_ns:
                since_inc = current_time_ns - conn.last_increase_time_ns
                if since_inc >= self.recovery_interval_ns:
                    conn.throttle_factor = min(
                        1.0, conn.throttle_factor + self.throttle_increase_step)
                    conn.last_increase_time_ns = current_time_ns

    def on_packet_sent(self, conn_id: int, current_time_ns: float) -> float:
        conn = self._ensure_conn(conn_id)
        conn.packets_sent += 1
        if conn.throttle_factor <= 0.01:
            return 1e9
        return 1.0 / conn.throttle_factor

    def get_throttle_factor(self, conn_id: int) -> float:
        return self._ensure_conn(conn_id).throttle_factor

    def get_effective_base_delay_ns(self, conn_id: int,
                                    base_delay_ns: float,
                                    current_time_ns: float = 0.0) -> float:
        """Get the effective inter-packet delay after throttle.
        Also triggers pending ECN response checks and recovery."""
        conn = self._ensure_conn(conn_id)
        if current_time_ns > 0:
            self._check_pending(conn, current_time_ns)
        if conn.throttle_factor <= 0.01:
            return 1e9
        return base_delay_ns / conn.throttle_factor

    def get_stats(self) -> dict:
        stats = {}
        for cid, conn in self.connections.items():
            stats[f"conn_{cid}"] = {
                "throttle_factor": conn.throttle_factor,
                "ecn_received": conn.ecn_received,
                "packets_sent": conn.packets_sent,
                "packets_received": conn.packets_received,
                "last_ecn_time_ns": conn.last_ecn_time_ns,
            }
        return stats

    def reset(self):
        self.connections.clear()

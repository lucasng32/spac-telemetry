"""
ECN (Explicit Congestion Notification) simulation module.

Models switch-side ECN marking triggered by CMS condition checks,
and per-port ECN statistics tracking. The ECN response delay is
handled by the endpoint model (ecn_response_delay_ns), not here.
"""

from dataclasses import dataclass
from typing import Dict, Optional


@dataclass
class ECNConfig:
    enabled: bool = True
    ecn_threshold_bytes: int = 2048


@dataclass
class ECNPerPortState:
    ecn_marks_sent: int = 0
    last_ecn_time_ns: float = 0.0
    ecn_threshold_bytes: int = 2048
    ecn_triggered_by_cms: bool = False


class ECNEngine:
    """Switch-side ECN marking engine.

    Triggered by CMS condition checks (count > threshold) in the
    telemetry tap. Records marks per output port for downstream
    endpoint model consumption.
    """

    def __init__(self, config: Optional[ECNConfig] = None):
        self.config = config or ECNConfig()
        self.port_states: Dict[int, ECNPerPortState] = {}

    def _ensure_port(self, port: int) -> ECNPerPortState:
        if port not in self.port_states:
            self.port_states[port] = ECNPerPortState(
                ecn_threshold_bytes=self.config.ecn_threshold_bytes
            )
        return self.port_states[port]

    def mark_ecn(self, port: int, current_time_ns: float) -> None:
        """Record an ECN mark on the given output port (CMS condition triggered)."""
        if not self.config.enabled:
            return
        state = self._ensure_port(port)
        state.ecn_marks_sent += 1
        state.last_ecn_time_ns = current_time_ns
        state.ecn_triggered_by_cms = True

    def has_recent_mark(self, port: int, window_ns: float,
                        current_time_ns: float) -> bool:
        """Check if an ECN mark was sent on this port within the given window."""
        state = self.port_states.get(port)
        if not state or state.ecn_marks_sent <= 0:
            return False
        return (current_time_ns - state.last_ecn_time_ns) < window_ns

    def get_stats(self) -> dict:
        stats = {}
        for port, state in self.port_states.items():
            stats[f"port_{port}"] = {
                "ecn_marks_sent": state.ecn_marks_sent,
                "last_ecn_time_ns": state.last_ecn_time_ns,
                "ecn_threshold_bytes": state.ecn_threshold_bytes,
                "ecn_triggered_by_cms": state.ecn_triggered_by_cms,
            }
        return stats

    def reset(self):
        self.port_states.clear()

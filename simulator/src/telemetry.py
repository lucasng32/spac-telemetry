"""
Telemetry simulation for sketch-based monitoring.

Simulates CMS (Count-Min Sketch) and HLL (HyperLogLog) components.
"""

from typing import List, Dict, Any, Optional
import math
import logging

from config import SwitchConfig, TelemetryType, TelemetryTask, LatencyEstimator
from packet import Metadata

logger = logging.getLogger(__name__)

class CountMinSketch:
    """
    Count-Min Sketch (CMS) simulator.
    """
    def __init__(self, width: int, depth: int):
        self.width = width
        self.depth = depth
        self.table = [[0] * width for _ in range(depth)]
        self.salts_a = [13, 17, 19, 23, 29, 31, 37, 41, 43, 47]
        self.salts_b = [101, 202, 303, 404, 505, 606, 707, 808, 909, 1010]
        
    def _hash(self, key: int, d: int) -> int:
        salt_a = self.salts_a[d % len(self.salts_a)]
        salt_b = self.salts_b[d % len(self.salts_b)]
        return ((key * salt_a + salt_b) % 1031) % self.width

    def process(self, key: int, weight: int):
        for d in range(self.depth):
            idx = self._hash(key, d)
            self.table[d][idx] += weight

    def estimate(self, key: int) -> int:
        """Return the CMS point estimate for a given key."""
        if self.depth == 0:
            return 0
        return min(self.table[d][self._hash(key, d)] for d in range(self.depth))

class HyperLogLog:
    """
    HyperLogLog (HLL) simulator.
    """
    def __init__(self, index_bits: int):
        self.index_bits = index_bits
        self.num_buckets = 1 << index_bits
        self.buckets = [0] * self.num_buckets
        
    def _clz(self, x: int, width: int) -> int:
        if x == 0:
            return width
        count = 0
        for i in range(width - 1, -1, -1):
            if (x >> i) & 1 == 0:
                count += 1
            else:
                break
        return count

    def _hash(self, key: int) -> int:
        # Simple MurmurHash3-like hash for simulation
        k = key & 0xFFFFFFFFFFFFFFFF
        k ^= k >> 33
        k = (k * 0xff51afd7ed558ccd) & 0xFFFFFFFFFFFFFFFF
        k ^= k >> 33
        k = (k * 0xc4ceb9fe1a85ec53) & 0xFFFFFFFFFFFFFFFF
        k ^= k >> 33
        return k

    def process(self, key: int):
        h = self._hash(key)
        bucket_idx = h >> (64 - self.index_bits)
        remainder_bits = 64 - self.index_bits
        remainder = h & ((1 << remainder_bits) - 1)
        rho = self._clz(remainder, remainder_bits) + 1
        if rho > self.buckets[bucket_idx]:
            self.buckets[bucket_idx] = rho

    def estimate(self) -> float:
        """Return HLL cardinality estimate using harmonic mean."""
        alpha_m = {16: 0.673, 32: 0.697, 64: 0.709}.get(
            self.num_buckets, 0.7213 / (1.0 + 1.079 / self.num_buckets))
        z = 1.0 / sum(2.0 ** (-b) for b in self.buckets)
        raw = alpha_m * self.num_buckets * self.num_buckets * z
        if raw <= 2.5 * self.num_buckets:
            zeros = sum(1 for b in self.buckets if b == 0)
            if zeros > 0:
                raw = self.num_buckets * math.log(self.num_buckets / zeros)
        return raw

class TelemetryEngine:
    """
    Telemetry pipeline engine acting as a transparent metadata tap.
    """
    def __init__(self, config: SwitchConfig):
        self.config = config
        self.cms_instances = []
        self.hll_instances = []
        self.cms_tasks = []
        self.hll_tasks = []

        self.latency = 0
        self.ii = 0
        self.processing_cycles = 0

        tasks = config.get_telemetry_tasks()
        if not tasks:
            self.latency = 1
            self.ii = 1

        for task in tasks:
            task.derive_dimensions(config.clock_frequency_mhz)
            if task.type == TelemetryType.CMS:
                w = task.width if task.width > 0 else 1024
                d = task.depth if task.depth > 0 else 4
                self.cms_instances.append(CountMinSketch(w, d))
                self.cms_tasks.append(task)
            elif task.type == TelemetryType.HLL:
                ib = task.index_bits if task.index_bits > 0 else 6
                self.hll_instances.append(HyperLogLog(ib))
                self.hll_tasks.append(task)

        for t in [TelemetryType.CMS, TelemetryType.HLL]:
            if (t == TelemetryType.CMS and self.cms_instances) or \
               (t == TelemetryType.HLL and self.hll_instances):
                self.latency = max(self.latency, LatencyEstimator.estimate_telemetry_latency(t))
                self.ii = max(self.ii, LatencyEstimator.estimate_telemetry_ii(t))
                
    def reset(self):
        for cms in self.cms_instances:
            cms.table = [[0] * cms.width for _ in range(cms.depth)]
        for hll in self.hll_instances:
            hll.buckets = [0] * hll.num_buckets
        self.processing_cycles = 0

    def process_metadata(self, metadata: Optional[Metadata]):
        """Process metadata through all telemetry sketches.

        Returns: dict with 'ecn_triggered' bool and 'triggered_tasks' list of (type, key, estimate, threshold).
        """
        result = {'ecn_triggered': False, 'triggered_tasks': []}
        if metadata is None:
            return result

        for i, cms in enumerate(self.cms_instances):
            task = self.cms_tasks[i] if i < len(self.cms_tasks) else None
            if task and task.bound_field:
                key = metadata.get_field(name=task.bound_field)
            else:
                key = metadata.get_field(name='flow_id')
            cms.process(key, metadata.pkt_len)

            # Check condition after updating the sketch
            estimate = cms.estimate(key)
            threshold = getattr(task, 'condition_threshold', 0) if task else 0
            if threshold > 0 and estimate > threshold:
                result['ecn_triggered'] = True
                result['triggered_tasks'].append({
                    'type': 'CMS', 'key': key,
                    'estimate': estimate, 'threshold': threshold,
                })

        for i, hll in enumerate(self.hll_instances):
            task = self.hll_tasks[i] if i < len(self.hll_tasks) else None
            if task and task.bound_field:
                key = metadata.get_field(name=task.bound_field)
            else:
                key = metadata.src_addr
            hll.process(key)

            estimate = int(hll.estimate())
            threshold = getattr(task, 'condition_threshold', 0) if task else 0
            if threshold > 0 and estimate >= threshold:
                result['ecn_triggered'] = True
                result['triggered_tasks'].append({
                    'type': 'HLL', 'key': key,
                    'estimate': estimate, 'threshold': threshold,
                })

        return result

    def get_statistics(self) -> dict:
        return {
            'cms_instances': len(self.cms_instances),
            'hll_instances': len(self.hll_instances),
            'latency': self.latency,
            'ii': self.ii
        }

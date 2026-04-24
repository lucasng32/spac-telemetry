"""
Telemetry simulation for sketch-based monitoring.

Simulates CMS (Count-Min Sketch) and HLL (HyperLogLog) components.
"""

from typing import List, Dict, Any, Optional
import math
import logging

from config import SwitchConfig, TelemetryType, LatencyEstimator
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
        # Simple simulated hash seeds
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

class TelemetryEngine:
    """
    Telemetry pipeline engine acting as a transparent metadata tap.
    """
    def __init__(self, config: SwitchConfig):
        self.config = config
        self.cms_instances = []
        self.hll_instances = []
        
        # [PLACEHOLDER] Overall telemetry pipeline latency/II
        self.latency = 1 
        self.ii = 1
        self.processing_cycles = 0

        for t_cfg in getattr(config, 'telemetry_configs', []):
            if t_cfg.type == TelemetryType.CMS:
                width = t_cfg.params.get('width', 1024)
                depth = t_cfg.params.get('depth', 4)
                self.cms_instances.append(CountMinSketch(width, depth))
                self.latency = max(self.latency, LatencyEstimator.estimate_telemetry_latency(t_cfg.type))
                self.ii = max(self.ii, LatencyEstimator.estimate_telemetry_ii(t_cfg.type))
            elif t_cfg.type == TelemetryType.HLL:
                index_bits = t_cfg.params.get('index_bits', 6)
                self.hll_instances.append(HyperLogLog(index_bits))
                self.latency = max(self.latency, LatencyEstimator.estimate_telemetry_latency(t_cfg.type))
                self.ii = max(self.ii, LatencyEstimator.estimate_telemetry_ii(t_cfg.type))
                
    def reset(self):
        for cms in self.cms_instances:
            cms.table = [[0] * cms.width for _ in range(cms.depth)]
        for hll in self.hll_instances:
            hll.buckets = [0] * hll.num_buckets
        self.processing_cycles = 0

    def process_metadata(self, metadata: Optional[Metadata]):
        if metadata is None:
            return
            
        # Tap into metadata for sketches
        for cms in self.cms_instances:
            # Using src_addr as a fallback for flow_id
            flow_id = getattr(metadata, 'flow_id', metadata.src_addr) 
            cms.process(flow_id, metadata.pkt_len)
            
        for hll in self.hll_instances:
            # HLL tracks unique src_keys
            hll.process(metadata.src_addr)

    def get_statistics(self) -> dict:
        return {
            'cms_instances': len(self.cms_instances),
            'hll_instances': len(self.hll_instances),
            'latency': self.latency,
            'ii': self.ii
        }

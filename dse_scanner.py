#!/usr/bin/env python3


import sys
import csv
import math
import argparse
from pathlib import Path
from dataclasses import dataclass, asdict, field
from typing import List, Dict, Any, Optional, Tuple, Union
from itertools import product
from copy import deepcopy

try:
    from tqdm import tqdm
except ImportError:
    class tqdm:
        def __init__(self, iterable=None, desc=None, unit=None, **kwargs):
            self.iterable = iterable
            self.desc = desc
            self.total = len(iterable) if iterable else 0
            self.n = 0
        
        def __iter__(self):
            for item in self.iterable:
                yield item
                self.n += 1
                if self.n % 10 == 0 or self.n == self.total:
                    print(f"\r{self.desc}: {self.n}/{self.total}", end="", flush=True)
        
        @staticmethod
        def write(msg):
            print(msg)

src_dir = Path(__file__).parent / "simulator" / "src"
if str(src_dir) not in sys.path:
    sys.path.insert(0, str(src_dir))

from config import (
    SwitchConfig, HashModuleType, BufferType, SchedulerType,
    LatencyEstimator, TelemetryType, TelemetryConfig, TelemetryTask,
    TelemetryResourceEstimator
)
from simulation import NetworkSimulator


@dataclass
class ResourcePrediction:
    hash_lut: int = 0
    hash_ff: int = 0
    hash_bram: int = 0
    
    rx_lut: int = 0
    rx_ff: int = 0
    rx_bram: int = 0
    
    sched_lut: int = 0
    sched_ff: int = 0
    sched_bram: int = 0
    
    buffer_bram: int = 0
    
    telemetry_lut: int = 0
    telemetry_ff: int = 0
    telemetry_bram: int = 0
    telemetry_dsp: int = 0
    
    total_lut: int = 0
    total_ff: int = 0
    total_bram: int = 0
    total_dsp: int = 0
    
    buffer_memory_bytes: int = 0


@dataclass
class SimulationResult:
    hash_module_type: str
    buffer_type: str
    scheduler_type: str
    num_ports: int
    global_voq_size: int
    axis_data_width: int
    clock_frequency_mhz: float
    queue_depth_log: int
    
    hash_lut: int
    hash_ff: int
    hash_bram: int
    rx_lut: int
    rx_ff: int
    rx_bram: int
    sched_lut: int
    sched_ff: int
    sched_bram: int
    buffer_bram: int 
    telemetry_lut: int
    telemetry_ff: int
    telemetry_bram: int
    total_lut: int
    total_ff: int
    total_bram: int
    buffer_memory_bytes: int
    
    packets_received: int
    packets_transmitted: int
    packets_dropped: int
    total_cycles: int
    avg_latency_ns: float
    max_latency_ns: float
    latency_99th_ns: float
    throughput_gbps: float
    voq_overflow: bool
    drop_rate: float
    
    rx_utilization: float
    hash_utilization: float
    scheduler_utilization: float
    
    line_rate_achieved_ratio: float
    
    phase: int = 1
    
    voq_sizes_str: str = ""
    
    original_total_memory: int = 0      
    optimized_total_memory: int = 0     
    bram_saving_pct: float = 0.0        
    performance_degradation_pct: float = 0.0 
    
    peak_voq_sizes_str: str = ""
    occupancy_hist: Dict[int, int] = field(default_factory=dict)


def analyze_trace(trace_file: str) -> Tuple[float, float, int]:
    """
    Analyze traffic trace to extract features for DSE.
    f = [Iburst, Haddr, Smin]
    """
    from trace_parser import TraceParser
    
    parser = TraceParser(trace_file)
    entries = parser.parse_all()
    if not entries:
        return 0.0, 0.0, 0
    
    # Smin: Minimum total packet size
    s_min = min(e.header_size + e.body_size for e in entries)
    
    # Haddr: Entropy of destination addresses
    dst_counts = {}
    for e in entries:
        dst_counts[e.dst_addr] = dst_counts.get(e.dst_addr, 0) + 1
    
    total_packets = len(entries)
    h_addr = 0.0
    for count in dst_counts.values():
        p = count / total_packets
        h_addr -= p * math.log2(p)
        
    # Iburst (IDC): Index of Dispersion for Counts
    if total_packets < 2:
        i_burst = 0.0
    else:
        min_t = min(e.time_ns for e in entries)
        max_t = max(e.time_ns for e in entries)
        duration = max_t - min_t
        num_windows = 100
        window_size = duration / num_windows
        if window_size == 0:
            i_burst = 0.0
        else:
            counts = [0] * num_windows
            for e in entries:
                idx = min(int((e.time_ns - min_t) / window_size), num_windows - 1)
                counts[idx] += 1
            
            mean_n = sum(counts) / num_windows
            var_n = sum((x - mean_n)**2 for x in counts) / (num_windows - 1) if num_windows > 1 else 0
            i_burst = var_n / mean_n if mean_n > 0 else 0.0
            
    return i_burst, h_addr, s_min


class ResourceEstimator:
    """Resource estimation with CSV-backed interpolation from synthesis data.
    
    Reads dse_results_switch_integrated.csv (columns: NP, hash_LUT, hash_FF,
    rx_LUT, rx_FF, sched_LUT, sched_FF, sched_BRAM, telemetry_*).
    Falls back to legacy polynomial models for MultiBankHash, iSLIP, and missing
    port counts.
    """
    
    BRAM_18K_BITS = 18 * 1024
    BASE_BUS_WIDTH = 1024  # Synthesis baseline for the integrated switch
    _CACHE = None           # Lazy-loaded CSV data
    
    @classmethod
    def _load_csv(cls):
        if cls._CACHE is not None:
            return cls._CACHE
        cls._CACHE = {}
        path = Path(__file__).resolve().parent / "dse_results_switch_integrated.csv"
        if not path.exists():
            return cls._CACHE
        with open(path) as f:
            for row in csv.DictReader(f):
                np = int(row['NP'])
                entry = {}
                for k, v in row.items():
                    if k == 'NP':
                        continue
                    try:
                        entry[k] = int(v)
                    except ValueError:
                        try:
                            entry[k] = float(v)
                        except ValueError:
                            entry[k] = v
                cls._CACHE[np] = entry
        return cls._CACHE
    
    @classmethod
    def _interp(cls, col: str, num_ports: int, default: int = 0) -> int:
        """Linear interpolate column 'col' from CSV against num_ports."""
        cache = cls._load_csv()
        if num_ports in cache and col in cache[num_ports]:
            return cache[num_ports][col]
        # Find nearest neighbours
        nps = sorted(cache.keys())
        if not nps:
            return default
        lo = max(n for n in nps if n <= num_ports) if any(n <= num_ports for n in nps) else nps[0]
        hi = min(n for n in nps if n >= num_ports) if any(n >= num_ports for n in nps) else nps[-1]
        if lo == hi:
            return cache[lo].get(col, default)
        v_lo = cache[lo].get(col, default)
        v_hi = cache[hi].get(col, default)
        t = (num_ports - lo) / (hi - lo) if hi != lo else 0
        return int(v_lo + t * (v_hi - v_lo))

    @staticmethod
    def _apply_bus_width_scaling(value: int, axis_data_width: int, 
                                 is_bram: bool = False) -> int:
        if is_bram:
            return value 
        ratio = axis_data_width / ResourceEstimator.BASE_BUS_WIDTH
        if ratio > 1:
            return int(value * ratio * 0.6)
        elif ratio < 1:
            return int(value * ratio * 1.2)
        return value
    
    @classmethod
    def estimate_hash_resources(cls, hash_type: HashModuleType, num_ports: int, 
                                hash_bits: int = 7,
                                axis_data_width: int = 1024) -> Tuple[int, int, int]:
        if hash_type == HashModuleType.FullLookupTable:
            lut = cls._interp('hash_LUT', num_ports, 1500)
            ff  = cls._interp('hash_FF',  num_ports,  200)
            bram = 0
        else:
            # MultiBankHash — not in integrated CSV, keep legacy model
            n = num_ports
            lut = int(716.5 * n**2 - 900 * n + 1296)
            ff  = int(198.667 * n**2 - 412.5 * n + 689.333)
            bram = 0 if hash_bits <= 8 else n
        lut = ResourceEstimator._apply_bus_width_scaling(lut, axis_data_width)
        ff  = ResourceEstimator._apply_bus_width_scaling(ff,  axis_data_width)
        return max(0, lut), max(0, ff), max(0, bram)
    
    @classmethod
    def estimate_rx_resources(cls, num_ports: int,
                              axis_data_width: int = 1024) -> Tuple[int, int, int]:
        lut = cls._interp('rx_LUT', num_ports, 140)
        ff  = cls._interp('rx_FF',  num_ports, 1100)
        bram = 0
        lut = ResourceEstimator._apply_bus_width_scaling(lut, axis_data_width)
        ff  = ResourceEstimator._apply_bus_width_scaling(ff,  axis_data_width)
        return lut, ff, bram
    
    @classmethod
    def estimate_scheduler_resources(cls, scheduler_type: SchedulerType, 
                                     buffer_type: BufferType,
                                     num_ports: int,
                                     queue_depth_log: int = 3,
                                     axis_data_width: int = 1024) -> Tuple[int, int, int]:
        if scheduler_type == SchedulerType.iSLIP:
            # iSLIP — not in integrated CSV, keep legacy model
            n = num_ports
            if buffer_type == BufferType.OneBufferPerPort:
                lut = int(943.75 * n**2 - 655.5 * n + 137)
                ff  = int(564.833 * n**2 + 3055.5 * n - 5021.333)
                bram = int(21.286 * n - 20)
            else:
                lut = int(744.583 * n**2 - 1000 * n + 1512.667)
                ff  = int(1023.167 * n**2 - 2398 * n + 5978.333)
                bram = int(92.571 * n - 180)
        else:
            # RoundRobin / EDRRM with NBuffersPerPort — from integrated CSV
            lut  = cls._interp('sched_LUT',  num_ports, 3000)
            ff   = cls._interp('sched_FF',   num_ports, 2000)
            bram = cls._interp('sched_BRAM', num_ports, 20)
        lut = ResourceEstimator._apply_bus_width_scaling(lut, axis_data_width)
        ff  = ResourceEstimator._apply_bus_width_scaling(ff,  axis_data_width)
        bram = ResourceEstimator._apply_bus_width_scaling(bram, axis_data_width)
        return max(0, lut), max(0, ff), max(0, bram)
    
    @staticmethod
    def estimate_buffer_bram(buffer_type: BufferType, num_ports: int,
                             global_voq_size: int,
                             axis_data_width: int = 512,
                             voq_sizes: List[int] = None) -> int:
        if voq_sizes:
            total_bytes = sum(s for s in voq_sizes if s > 0)
        elif buffer_type == BufferType.OneBufferPerPort:
            total_bytes = global_voq_size * num_ports
        else:
            total_bytes = global_voq_size * num_ports * (num_ports - 1)
        
        if total_bytes <= 0:
            return 0
        
        BRAM_18K_CAPACITY_BYTES = 2048
        
        brams_parallel = math.ceil(axis_data_width / 36)
        
        depth_per_group = 512  # entries
        bytes_per_entry = axis_data_width // 8
        capacity_per_group = depth_per_group * bytes_per_entry
        
        groups_needed = math.ceil(total_bytes / capacity_per_group)
        
        total_brams = brams_parallel * groups_needed
        
        return total_brams

    @staticmethod
    def estimate_buffer_memory(buffer_type: BufferType, num_ports: int,
                               global_voq_size: int,
                               voq_sizes: List[int] = None) -> int:
        if voq_sizes:
            return sum(voq_sizes)
        
        if buffer_type == BufferType.OneBufferPerPort:
            return global_voq_size * num_ports
        else:
            return global_voq_size * num_ports * (num_ports - 1)
    
    @classmethod
    def estimate_telemetry_resources(cls, telemetry_configs: List[TelemetryConfig],
                                       num_ports: int = 8) -> Tuple[int, int, int, int]:
        """Calibrated telemetry resource estimates from per-task parametric models."""
        lut = ff = bram = dsp = 0
        if not telemetry_configs:
            return lut, ff, bram, dsp

        for cfg in telemetry_configs:
            task = TelemetryTask.from_telemetry_config(cfg)
            task.derive_dimensions()
            est = task.estimate_resources()
            lut += est.get('LUT', 0)
            ff  += est.get('FF', 0)
            bram += est.get('BRAM', 0)
            dsp += est.get('DSP', 0)

        return lut, ff, bram, dsp

    @classmethod
    def estimate_total_resources(cls, config: SwitchConfig, 
                                 voq_sizes: List[int] = None) -> ResourcePrediction:
        pred = ResourcePrediction()
        
        axis_width = config.axis_data_width
        
        # Hash
        pred.hash_lut, pred.hash_ff, pred.hash_bram = cls.estimate_hash_resources(
            config.hash_module_type, config.num_ports, config.hash_bits, axis_width
        )
        
        # RX
        pred.rx_lut, pred.rx_ff, pred.rx_bram = cls.estimate_rx_resources(
            config.num_ports, axis_width
        )
        
        # Scheduler
        pred.sched_lut, pred.sched_ff, pred.sched_bram = cls.estimate_scheduler_resources(
            config.scheduler_type, config.buffer_type,
            config.num_ports, config.max_queue_depth_log, axis_width
        )
        
        # Buffer BRAM
        pred.buffer_bram = cls.estimate_buffer_bram(
            config.buffer_type, config.num_ports,
            config.global_voq_size, config.axis_data_width, voq_sizes
        )
        
        # Telemetry
        pred.telemetry_lut, pred.telemetry_ff, pred.telemetry_bram, pred.telemetry_dsp = \
            cls.estimate_telemetry_resources(
                getattr(config, 'telemetry_configs', []), config.num_ports
            )
        
        # Buffer memory
        pred.buffer_memory_bytes = cls.estimate_buffer_memory(
            config.buffer_type, config.num_ports,
            config.global_voq_size, voq_sizes
        )
        
        # Total
        pred.total_lut = pred.hash_lut + pred.rx_lut + pred.sched_lut + pred.telemetry_lut
        pred.total_ff = pred.hash_ff + pred.rx_ff + pred.sched_ff + pred.telemetry_ff
        pred.total_bram = pred.hash_bram + pred.rx_bram + pred.buffer_bram + pred.telemetry_bram
        pred.total_dsp = pred.telemetry_dsp
        
        return pred


def calculate_queue_depth_log(global_voq_size: int, axis_data_width: int) -> int:
    queue_depth = global_voq_size
    if queue_depth <= 1:
        return 0
    return max(1, math.ceil(math.log2(queue_depth)))


def next_power_of_2(x: int, minimum: int = 64) -> int:
    if x <= minimum:
        return minimum
    return 1 << (x - 1).bit_length()


def run_single_simulation(config: SwitchConfig, topology_file: str, 
                          trace_file: str, max_time_ns: float) -> Dict[str, Any]:
    sim = NetworkSimulator(config)
    sim.load_topology(topology_file)
    sim.schedule_packet_injection(trace_file)
    stats = sim.run_simulation(max_time_ns=max_time_ns)
    
    switch_id = list(stats['switches'].keys())[0]
    sw_stats = stats['switches'][switch_id]
    
    buffer_stats = sw_stats.get('buffer', {})
    total_dropped_overflow = buffer_stats.get('total_dropped_overflow', 0)
    voq_overflow = total_dropped_overflow > 0
    
    module_activity = sw_stats.get('module_activity', {})
    
    rx_util = 0.0
    if 'rx_engine' in module_activity:
        rx_agg = module_activity['rx_engine'].get('aggregate', {})
        rx_util = rx_agg.get('utilization', 0.0)
    
    hash_util = module_activity.get('hash_engine', {}).get('utilization', 0.0)
    sched_util = module_activity.get('scheduler', {}).get('utilization', 0.0)
    
    line_rate_stats = sw_stats.get('line_rate_stats', {})
    achieved = line_rate_stats.get('achieved_cycles', 0)
    missed = line_rate_stats.get('missed_cycles', 0)
    line_rate_ratio = achieved / max(1, achieved + missed)
    
    peak_voq_sizes = buffer_stats.get('peak_voq_sizes', {})
    peak_voq_sizes_flat = buffer_stats.get('peak_voq_sizes_flat', [])
    
    return {
        'packets_received': sw_stats.get('packets_received', 0),
        'packets_transmitted': sw_stats.get('packets_transmitted', 0),
        'packets_dropped': sw_stats.get('packets_dropped', 0),
        'total_cycles': sw_stats.get('current_cycle', 0),
        'avg_latency_ns': sw_stats.get('average_latency_ns', 0.0),
        'max_latency_ns': 0.0, 
        'latency_99th_ns': stats['network'].get('latency_99th_ns', 0.0),
        'throughput_gbps': sw_stats.get('throughput_gbps', 0.0),
        'voq_overflow': voq_overflow,
        'drop_rate': sw_stats.get('drop_rate', 0.0),
        'rx_utilization': rx_util,
        'hash_utilization': hash_util,
        'scheduler_utilization': sched_util,
        'line_rate_achieved_ratio': line_rate_ratio,
        'peak_voq_sizes': peak_voq_sizes,
        'peak_voq_sizes_flat': peak_voq_sizes_flat,
        'buffer_stats': buffer_stats,
        'occupancy_hist': buffer_stats.get('occupancy_hist', {}),
    }


def generate_phase1_configurations(num_ports: int, 
                                   large_voq_size: int = 1048576,
                                   telemetry_configs: List[TelemetryConfig] = None) -> List[SwitchConfig]:
    configs = []
    
    hash_types = [HashModuleType.FullLookupTable, HashModuleType.MultiBankHash]
    buffer_types = [BufferType.OneBufferPerPort, BufferType.NBuffersPerPort]
    scheduler_types = [SchedulerType.RoundRobin, SchedulerType.iSLIP, SchedulerType.EDRRM]
    data_widths = [256, 512, 1024]
    clock_freq = 250.0 
    
    for hash_type, buffer_type, sched_type, width in product(
        hash_types, buffer_types, scheduler_types, data_widths
    ):
        queue_depth_log = calculate_queue_depth_log(large_voq_size, width)
        
        config = SwitchConfig(
            num_ports=num_ports,
            hash_module_type=hash_type,
            buffer_type=buffer_type,
            scheduler_type=sched_type,
            telemetry_configs=telemetry_configs if telemetry_configs else [],
            global_voq_size=large_voq_size,
            voq_sizes=None,
            axis_data_width=width,
            clock_frequency_mhz=clock_freq,
            max_queue_depth_log=queue_depth_log,
            max_queue_depth=2**queue_depth_log,
        )
        configs.append(config)
    
    return configs


def compute_optimized_voq_sizes(peak_sizes: Union[Dict, List], 
                                buffer_type: BufferType, 
                                num_ports: int,
                                min_voq_size: int = 64) -> List[int]:
    if buffer_type == BufferType.OneBufferPerPort:
        if isinstance(peak_sizes, dict):
            voq_sizes = []
            for dst in range(num_ports):
                peak = peak_sizes.get(dst, 0)
                size = next_power_of_2(peak, min_voq_size) if peak > 0 else min_voq_size
                voq_sizes.append(size)
        else:
            voq_sizes = [next_power_of_2(p, min_voq_size) if p > 0 else min_voq_size 
                        for p in peak_sizes[:num_ports]]
        return voq_sizes
    else:
        if isinstance(peak_sizes, dict):
            voq_sizes = []
            for src in range(num_ports):
                for dst in range(num_ports):
                    if src == dst:
                        voq_sizes.append(0) 
                    else:
                        peak = peak_sizes.get((src, dst), 0)
                        size = next_power_of_2(peak, min_voq_size) if peak > 0 else min_voq_size
                        voq_sizes.append(size)
        else:
            voq_sizes = []
            for i, p in enumerate(peak_sizes):
                src = i // num_ports
                dst = i % num_ports
                if src == dst:
                    voq_sizes.append(0)
                else:
                    size = next_power_of_2(p, min_voq_size) if p > 0 else min_voq_size
                    voq_sizes.append(size)
        return voq_sizes


def run_phase2_optimization(best_config: SwitchConfig,
                            phase1_result: SimulationResult,
                            peak_voq_sizes: Union[Dict, List],
                            topology_file: str,
                            trace_file: str,
                            max_time_ns: float,
                            min_voq_size: int = 64,
                            max_drop_rate: float = 0.01) -> List[SimulationResult]:
    results = []
    num_ports = best_config.num_ports
    buffer_type = best_config.buffer_type
    
    print(f"\n{'='*60}")
    print(f"Phase 2: Buffer Optimization")
    print(f"Config: {best_config.hash_module_type.value}/{best_config.buffer_type.value}/"
          f"{best_config.scheduler_type.value} Width={best_config.axis_data_width}")
    print()
    
    optimized_voq_sizes = compute_optimized_voq_sizes(
        peak_voq_sizes, buffer_type, num_ports, min_voq_size
    )
    
    if buffer_type == BufferType.OneBufferPerPort:
        for dst in range(num_ports):
            peak = peak_voq_sizes.get(dst, 0) if isinstance(peak_voq_sizes, dict) else peak_voq_sizes[dst]
            opt = optimized_voq_sizes[dst]
            print(f"  dst_{dst}: peak={peak}B -> opt={opt}B")
    else:
        for src in range(num_ports):
            for dst in range(num_ports):
                if src != dst:
                    idx = src * num_ports + dst
                    if isinstance(peak_voq_sizes, dict):
                        peak = peak_voq_sizes.get((src, dst), 0)
                    else:
                        peak = peak_voq_sizes[idx]
                    opt = optimized_voq_sizes[idx]
                    if peak > 0 or opt > min_voq_size:
                        print(f"  {src}->{dst}: peak={peak}B -> opt={opt}B")
    
    original_memory = phase1_result.buffer_memory_bytes
    optimized_memory = sum(optimized_voq_sizes)
    saving_pct = (original_memory - optimized_memory) / max(1, original_memory) * 100
    
    
    opt_config = SwitchConfig(
        num_ports=num_ports,
        hash_module_type=best_config.hash_module_type,
        buffer_type=buffer_type,
        scheduler_type=best_config.scheduler_type,
        global_voq_size=min_voq_size, 
        voq_sizes=optimized_voq_sizes,
        axis_data_width=best_config.axis_data_width,
        clock_frequency_mhz=best_config.clock_frequency_mhz,
        max_queue_depth_log=best_config.max_queue_depth_log,
        max_queue_depth=best_config.max_queue_depth,
    )
    
    
    max_iterations = 5
    current_voq_sizes = optimized_voq_sizes.copy()
    
    for iteration in range(max_iterations):
        opt_config.voq_sizes = current_voq_sizes
        
        sim_result = run_single_simulation(opt_config, topology_file, trace_file, max_time_ns)
        
        resources = ResourceEstimator.estimate_total_resources(opt_config, current_voq_sizes)
        
        current_memory = sum(current_voq_sizes)
        current_saving = (original_memory - current_memory) / max(1, original_memory) * 100
        
        perf_change = 0.0
        if phase1_result.avg_latency_ns > 0:
            perf_change = (sim_result['avg_latency_ns'] - phase1_result.avg_latency_ns) / phase1_result.avg_latency_ns * 100
        
        drop_rate = sim_result['drop_rate']
        drops = sim_result['packets_dropped']
        
        print(f"  Iteration {iteration + 1}: Dropped packets = {drops} ({drop_rate*100:.2f}%), "
              f"Latency change = {perf_change:+.1f}%")
        
        result = SimulationResult(
            hash_module_type=opt_config.hash_module_type.value,
            buffer_type=opt_config.buffer_type.value,
            scheduler_type=opt_config.scheduler_type.value,
            num_ports=num_ports,
            global_voq_size=min_voq_size,
            axis_data_width=opt_config.axis_data_width,
            clock_frequency_mhz=opt_config.clock_frequency_mhz,
            queue_depth_log=opt_config.max_queue_depth_log,
            
            hash_lut=resources.hash_lut,
            hash_ff=resources.hash_ff,
            hash_bram=resources.hash_bram,
            rx_lut=resources.rx_lut,
            rx_ff=resources.rx_ff,
            rx_bram=resources.rx_bram,
            sched_lut=resources.sched_lut,
            sched_ff=resources.sched_ff,
            sched_bram=resources.sched_bram,
            buffer_bram=resources.buffer_bram,
            total_lut=resources.total_lut,
            total_ff=resources.total_ff,
            total_bram=resources.total_bram,
            buffer_memory_bytes=current_memory,
            
            packets_received=sim_result['packets_received'],
            packets_transmitted=sim_result['packets_transmitted'],
            packets_dropped=sim_result['packets_dropped'],
            total_cycles=sim_result['total_cycles'],
            avg_latency_ns=sim_result['avg_latency_ns'],
            max_latency_ns=sim_result['max_latency_ns'],
            throughput_gbps=sim_result['throughput_gbps'],
            voq_overflow=sim_result['voq_overflow'],
            drop_rate=drop_rate,
            
            rx_utilization=sim_result['rx_utilization'],
            hash_utilization=sim_result['hash_utilization'],
            scheduler_utilization=sim_result['scheduler_utilization'],
            line_rate_achieved_ratio=sim_result['line_rate_achieved_ratio'],
            
            phase=2,
            voq_sizes_str=",".join(map(str, current_voq_sizes)),
            original_total_memory=original_memory,
            optimized_total_memory=current_memory,
            bram_saving_pct=current_saving,
            performance_degradation_pct=perf_change,
            peak_voq_sizes_str="",
        )
        results.append(result)
        
        if drop_rate <= max_drop_rate:
            print(f"\n✓ Success! Drop rate {drop_rate*100:.2f}% <= {max_drop_rate*100:.1f}%")
            break
        


        new_peaks = sim_result.get('peak_voq_sizes', {})
        new_peaks_flat = sim_result.get('peak_voq_sizes_flat', [])
        
        if new_peaks or new_peaks_flat:

            if buffer_type == BufferType.OneBufferPerPort:
                for dst in range(num_ports):
                    peak = new_peaks.get(dst, 0) if new_peaks else (new_peaks_flat[dst] if dst < len(new_peaks_flat) else 0)
                    if peak > current_voq_sizes[dst]:
                        current_voq_sizes[dst] = next_power_of_2(peak, min_voq_size)
            else:
                for src in range(num_ports):
                    for dst in range(num_ports):
                        if src != dst:
                            idx = src * num_ports + dst
                            if new_peaks:
                                peak = new_peaks.get((src, dst), 0)
                            else:
                                peak = new_peaks_flat[idx] if idx < len(new_peaks_flat) else 0
                            if peak > current_voq_sizes[idx]:
                                current_voq_sizes[idx] = next_power_of_2(peak, min_voq_size)
        else:

            for i in range(len(current_voq_sizes)):
                if current_voq_sizes[i] > 0:
                    current_voq_sizes[i] *= 2
    else:
        print(f"\nWarning: Reached maximum iterations. Current drop rate: {drop_rate*100:.2f}%")
    
    return results


def select_top_n_candidates(results: List[SimulationResult], 
                            sim_results_data: List[Dict],
                            configs: List[SwitchConfig],
                            top_n: int = 1) -> List[Tuple[SwitchConfig, SimulationResult, Union[Dict, List]]]:
    candidates = []
    for i, (result, sim_data, config) in enumerate(zip(results, sim_results_data, configs)):
        if result.packets_dropped == 0: 
            peak_voq = sim_data.get('peak_voq_sizes', {})
            if not peak_voq:
                peak_voq = sim_data.get('peak_voq_sizes_flat', [])
            candidates.append({
                'config': config,
                'result': result,
                'peak_voq': peak_voq,
                'latency': result.avg_latency_ns,
                'throughput': result.throughput_gbps,
            })
    
    if not candidates:
        return []
    
    candidates.sort(key=lambda x: (x['latency'], -x['throughput']))
    
    selected = []
    seen_arch = set()
    
    for c in candidates:
        if len(selected) >= top_n:
            break
        
        arch_key = (c['result'].hash_module_type, 
                   c['result'].buffer_type, 
                   c['result'].scheduler_type,
                   c['result'].axis_data_width)
        
        if arch_key not in seen_arch or len(selected) < top_n // 2:
            selected.append((c['config'], c['result'], c['peak_voq']))
            seen_arch.add(arch_key)
    
    for c in candidates:
        if len(selected) >= top_n:
            break
        item = (c['config'], c['result'], c['peak_voq'])
        if item not in selected:
            selected.append(item)
    
    return selected[:top_n]


def find_optimal_queue_depth(occupancy_hist: Dict[Union[int, str], int], target_epsilon: float) -> int:
    """
    Find optimal queue depth from occupancy histogram for a target drop rate epsilon.
    P(depth > d_opt) <= epsilon
    """
    if not occupancy_hist:
        return 64
    
    # Convert string keys to int if necessary
    hist = {int(k): v for k, v in occupancy_hist.items()}
    
    total_samples = sum(hist.values())
    if total_samples == 0:
        return 64
        
    sorted_items = sorted(hist.items())
    
    target_cumulative = (1.0 - target_epsilon) * total_samples
    cumulative = 0
    for depth, count in sorted_items:
        cumulative += count
        if cumulative >= target_cumulative:
            return max(64, depth)
            
    return max(64, sorted_items[-1][0])


def run_dse_scan(topology_file: str, trace_file: str, output_file: str,
                 max_time_ns: float = 100000.0, num_ports: int = 8,
                 link_rate_gbps: float = 100.0,
                 delta: float = 0.1,
                 sla_latency_ns: float = 1000.0,
                 target_epsilon: float = 0.01,
                 max_bram: int = 2000,
                 max_lut: int = 800000,
                 max_dsp: int = 1000,
                 top_k: int = 3,
                 min_voq_size: int = 64,
                 large_voq_size: int = 1048576,
                 telemetry_configs: List[TelemetryConfig] = None):
    
    if not Path(topology_file).exists():
        print(f"Error: Topology file not found: {topology_file}")
        return
    if not Path(trace_file).exists():
        print(f"Error: Trace file not found: {trace_file}")
        return
    
    print(f"="*60)
    print(f"SPAC Design Space Exploration Scanner")
    print(f"Topology: {topology_file}, Trace: {trace_file}")
    print(f"Constraints: SLA Latency={sla_latency_ns}ns, Max BRAM={max_bram}, Max LUT={max_lut}, Max DSP={max_dsp}")
    print(f"Parameters: LinkRate={link_rate_gbps}Gbps, Delta={delta}")
    print(f"="*60)
    
    # Stage 1: Static Pruning
    print("\nStage 1: Static Pruning...")
    i_burst, h_addr, s_min = analyze_trace(trace_file)
    print(f"  Trace Analysis: Iburst={i_burst:.2f}, Haddr={h_addr:.2f}, Smin={s_min}B")
    
    t_arrival = (s_min * 8) / link_rate_gbps # in ns
    print(f"  T_arrival (at {link_rate_gbps}Gbps) = {t_arrival:.2f}ns")
    
    all_configs = generate_phase1_configurations(num_ports, large_voq_size,
                                                 telemetry_configs)
    active_configs = []
    
    for config in all_configs:
        ii_sched = LatencyEstimator.estimate_scheduler_ii(config.scheduler_type)
        ii_telemetry = 0
        if hasattr(config, 'telemetry_configs') and config.telemetry_configs:
            ii_telemetry = 2
        ii = max(ii_sched, ii_telemetry)
        t_proc = ii / config.clock_frequency_mhz * 1000.0

        if t_proc > (1 + delta) * t_arrival:
            continue

        resources = ResourceEstimator.estimate_total_resources(config)
        non_buffer_bram = resources.total_bram - resources.buffer_bram
        if non_buffer_bram > max_bram:
            continue
        if resources.total_lut > max_lut:
            continue
        if resources.total_dsp > max_dsp:
            continue

        active_configs.append(config)
            
    print(f"  Pruned {len(all_configs) - len(active_configs)} configs. {len(active_configs)} remaining.")
    
    # Stage 2: Coarse-grained Profiling (Surrogate Model)
    print("\nStage 2: Coarse-grained Profiling...")
    results: List[SimulationResult] = []
    valid_results: List[SimulationResult] = []
    
    for config in tqdm(active_configs, desc="Stage 2", unit="config"):
        try:
            resources = ResourceEstimator.estimate_total_resources(config)
            
            sim_result = run_single_simulation(
                config, topology_file, trace_file, max_time_ns
            )
            
            result = SimulationResult(
                hash_module_type=config.hash_module_type.value,
                buffer_type=config.buffer_type.value,
                scheduler_type=config.scheduler_type.value,
                num_ports=config.num_ports,
                global_voq_size=config.global_voq_size,
                axis_data_width=config.axis_data_width,
                clock_frequency_mhz=config.clock_frequency_mhz,
                queue_depth_log=config.max_queue_depth_log,
                
                hash_lut=resources.hash_lut,
                hash_ff=resources.hash_ff,
                hash_bram=resources.hash_bram,
                rx_lut=resources.rx_lut,
                rx_ff=resources.rx_ff,
                rx_bram=resources.rx_bram,
                sched_lut=resources.sched_lut,
                sched_ff=resources.sched_ff,
                sched_bram=resources.sched_bram,
                buffer_bram=resources.buffer_bram,
                telemetry_lut=resources.telemetry_lut,
                telemetry_ff=resources.telemetry_ff,
                telemetry_bram=resources.telemetry_bram,
                total_lut=resources.total_lut,
                total_ff=resources.total_ff,
                total_bram=resources.total_bram,
                buffer_memory_bytes=resources.buffer_memory_bytes,
                
                packets_received=sim_result['packets_received'],
                packets_transmitted=sim_result['packets_transmitted'],
                packets_dropped=sim_result['packets_dropped'],
                total_cycles=sim_result['total_cycles'],
                avg_latency_ns=sim_result['avg_latency_ns'],
                max_latency_ns=sim_result['max_latency_ns'],
                latency_99th_ns=sim_result['latency_99th_ns'],
                throughput_gbps=sim_result['throughput_gbps'],
                voq_overflow=sim_result['voq_overflow'],
                drop_rate=sim_result['drop_rate'],
                rx_utilization=sim_result['rx_utilization'],
                hash_utilization=sim_result['hash_utilization'],
                scheduler_utilization=sim_result['scheduler_utilization'],
                line_rate_achieved_ratio=sim_result['line_rate_achieved_ratio'],
                
                phase=2,
                occupancy_hist=sim_result.get('occupancy_hist', {})
            )
            results.append(result)
            
            if result.latency_99th_ns <= sla_latency_ns:
                valid_results.append(result)
                tqdm.write(f"  ✓ {config.hash_module_type.value}/{config.scheduler_type.value} W={config.axis_data_width} "
                          f"Lat99={result.latency_99th_ns:.1f}ns -> Valid")
            else:
                tqdm.write(f"  ✗ {config.hash_module_type.value}/{config.scheduler_type.value} W={config.axis_data_width} "
                          f"Lat99={result.latency_99th_ns:.1f}ns -> SLA Violation")
            
        except Exception as e:
            tqdm.write(f"✗ Error running config: {e}")
            continue
            
    # Stage 3: Statistical Sizing
    print("\nStage 3: Statistical Sizing...")
    valid_results.sort(key=lambda x: x.latency_99th_ns)
    
    optimal_configs: List[SimulationResult] = []
    
    for res in valid_results[:top_k]:
        d_opt = find_optimal_queue_depth(res.occupancy_hist, target_epsilon)
        
        # Align to BRAM
        # Create a temporary config to estimate resources
        temp_config = SwitchConfig(
            num_ports=res.num_ports,
            hash_module_type=HashModuleType(res.hash_module_type),
            buffer_type=BufferType(res.buffer_type),
            scheduler_type=SchedulerType(res.scheduler_type),
            global_voq_size=d_opt,
            axis_data_width=res.axis_data_width,
            clock_frequency_mhz=res.clock_frequency_mhz
        )
        
        resources = ResourceEstimator.estimate_total_resources(temp_config)
        
        # Add back telemetry resources since temp_config doesn't have telemetry_configs
        resources.telemetry_lut = res.telemetry_lut
        resources.telemetry_ff = res.telemetry_ff
        resources.telemetry_bram = res.telemetry_bram
        resources.total_lut += res.telemetry_lut
        resources.total_ff += res.telemetry_ff
        resources.total_bram += res.telemetry_bram
        
        if resources.total_bram <= max_bram:
            print(f"  Candidate: {res.hash_module_type}/{res.scheduler_type} W={res.axis_data_width}")
            print(f"    d_opt={d_opt}B, total_bram={resources.total_bram} (limit={max_bram}) -> PASSED")
            
            # Final verification with optimized buffer
            opt_sim_result = run_single_simulation(
                temp_config, topology_file, trace_file, max_time_ns
            )
            
            final_res = deepcopy(res)
            final_res.phase = 3
            final_res.global_voq_size = d_opt
            final_res.total_bram = resources.total_bram
            final_res.total_lut = resources.total_lut
            final_res.total_ff = resources.total_ff
            final_res.buffer_bram = resources.buffer_bram
            final_res.buffer_memory_bytes = resources.buffer_memory_bytes
            final_res.avg_latency_ns = opt_sim_result['avg_latency_ns']
            final_res.latency_99th_ns = opt_sim_result['latency_99th_ns']
            final_res.drop_rate = opt_sim_result['drop_rate']
            
            # Populate voq_sizes_str for spac_builder.hpp compatibility
            # In Stage 3, we use a uniform size d_opt for all VOQs
            num_voqs = res.num_ports if res.buffer_type == BufferType.OneBufferPerPort.value else res.num_ports * res.num_ports
            final_res.voq_sizes_str = ",".join([str(d_opt)] * num_voqs)
            
            optimal_configs.append(final_res)
        else:
            print(f"  Candidate: {res.hash_module_type}/{res.scheduler_type} W={res.axis_data_width}")
            print(f"    d_opt={d_opt}B, total_bram={resources.total_bram} (limit={max_bram}) -> RESOURCE OVERFLOW")

    all_results = results + optimal_configs
    
    if all_results:
        output_path = Path(output_file)
        output_path.parent.mkdir(parents=True, exist_ok=True)
        
        with open(output_path, 'w', newline='', encoding='utf-8') as f:
            # Use field names from first result
            field_names = list(asdict(all_results[0]).keys())
            if 'occupancy_hist' in field_names:
                field_names.remove('occupancy_hist')
            
            writer = csv.DictWriter(f, fieldnames=field_names)
            writer.writeheader()
            for result in all_results:
                d = asdict(result)
                # Ensure voq_overflow is "True" or "False" as a string for C++ comparison
                d['voq_overflow'] = str(d['voq_overflow'])
                
                # Remove occupancy_hist from CSV as it's too large
                if 'occupancy_hist' in d:
                    del d['occupancy_hist']
                writer.writerow(d)
        
        print(f"\nResults written to: {output_path}")
        print(f"Total configurations evaluated: {len(results)}")
        if optimal_configs:
            print(f"Optimal configuration found: Latency={optimal_configs[0].latency_99th_ns:.1f}ns, BRAM={optimal_configs[0].total_bram}")
    else:
        print("No valid results to write")


def main():
    parser = argparse.ArgumentParser(
        description="SPAC Design Space Exploration (DSE) Scanner - Matching Algorithm 1",
        formatter_class=argparse.RawDescriptionHelpFormatter
    )
    
    parser.add_argument('-t', '--topology', required=True, help="Network topology CSV")
    parser.add_argument('-r', '--trace', required=True, help="Traffic trace CSV")
    parser.add_argument('-o', '--output', required=True, help="Output CSV results")
    parser.add_argument('-m', '--max-time', type=float, default=100000.0, help="Max simulation time (ns)")
    parser.add_argument('-p', '--ports', type=int, default=8, help="Number of ports")
    
    # Algorithm 1 Parameters
    parser.add_argument('--link-rate', type=float, default=100.0, help="Link rate (Gbps) for Stage 1 pruning")
    parser.add_argument('--delta', type=float, default=0.1, help="Timing relaxation factor (delta)")
    parser.add_argument('--sla-latency', type=float, default=1000.0, help="SLA Latency constraint (99th percentile, ns)")
    parser.add_argument('--epsilon', type=float, default=0.01, help="Target tail drop rate (epsilon) for sizing")
    parser.add_argument('--max-bram', type=int, default=2000, help="Maximum BRAM capacity constraint")
    parser.add_argument('--max-lut', type=int, default=800000, help="Maximum LUT capacity constraint")
    parser.add_argument('--max-dsp', type=int, default=1000, help="Maximum DSP capacity constraint")
    parser.add_argument('--top-k', type=int, default=3, help="Top K candidates for Stage 3")
    
    parser.add_argument('--telemetry-configs', type=str, default=None,
                        help="JSON list of telemetry configs, e.g. '[{\"type\":\"CMS\",\"width\":200,\"depth\":4,\"acc\":4,\"bypass\":4}]'")
    
    # Other parameters
    parser.add_argument('--min-voq-size', type=int, default=64)
    parser.add_argument('--large-buffer', type=int, default=1048576, help="Initial large buffer size for profiling")
    
    args = parser.parse_args()

    telemetry_configs = None
    if args.telemetry_configs:
        import json
        raw_list = json.loads(args.telemetry_configs)
        telemetry_configs = []
        for item in raw_list:
            tc = TelemetryConfig(
                type=TelemetryType(item['type']),
                params={k: v for k, v in item.items() if k not in ('type', 'acc', 'bypass', 'key_name', 'key_width', 'condition_threshold', 'ecn_delay_ns')}
            )
            if 'acc' in item:
                tc.acc = item['acc']
            if 'bypass' in item:
                tc.bypass = item['bypass']
            if 'key_name' in item:
                tc.key_name = item['key_name']
            if 'key_width' in item:
                tc.key_width = item['key_width']
            if 'condition_threshold' in item:
                tc.condition_threshold = item['condition_threshold']
            if 'ecn_delay_ns' in item:
                tc.ecn_delay_ns = float(item['ecn_delay_ns'])
            telemetry_configs.append(tc)
    
    try:
        run_dse_scan(
            topology_file=args.topology,
            trace_file=args.trace,
            output_file=args.output,
            max_time_ns=args.max_time,
            num_ports=args.ports,
            link_rate_gbps=args.link_rate,
            delta=args.delta,
            sla_latency_ns=args.sla_latency,
            target_epsilon=args.epsilon,
            max_bram=args.max_bram,
            max_lut=args.max_lut,
            max_dsp=args.max_dsp,
            top_k=args.top_k,
            min_voq_size=args.min_voq_size,
            large_voq_size=args.large_buffer,
            telemetry_configs=telemetry_configs
        )
        return 0
    except Exception as e:
        import traceback
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    sys.exit(main())

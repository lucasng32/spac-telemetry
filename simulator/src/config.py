"""
Switch configuration management module.

This module provides configuration classes and utilities for network switch simulation.
Supports both simple configurations (global_voq_size) and detailed configurations (per-port voq_sizes).

Key Components:
- HashModuleType, BufferType, SchedulerType: Configuration enumerations
- SwitchConfig: Main configuration class with validation
- load_config, save_config: YAML configuration I/O
- LatencyEstimator: HLS-based latency estimation (from estimation.txt)
- BusBandwidthModel: Bus bandwidth calculations

Timing Models (from HLS estimation):
- RX: Latency=2, II=1
- FullLookupTable: Latency=ceil(N/2)+1, II=1  
- MultiBankHash: Latency=max(4,N+2), II=3
- iSLIP (1b1p): Latency=0.679N+6.5, II=4
- RoundRobin (nb1p): Latency=0.679N+3.5, II=1

Buffer Types:
- OneBufferPerPort (1b1p): One shared queue per output port
  - Total: N queues
  - Configuration: global_voq_size (single size) or voq_sizes[N] (per-port sizes)
  
- NBuffersPerPort (nb1p/VOQ): One queue per (src, dst) pair
  - Total: N×N queues (src==dst queues are unused)
  - Configuration: global_voq_size (single size) or voq_sizes[N*N] (per-pair sizes)
  - Index mapping: voq_sizes[src*N + dst] for queue from src to dst
"""

import yaml
from enum import Enum
from typing import Dict, Optional, List, Union
from dataclasses import dataclass, field


class HashModuleType(Enum):
    """Hash module type enumeration."""
    MultiBankHash = "MultiBankHash"
    FullLookupTable = "FullLookupTable"


class BufferType(Enum):
    """Buffer organization type enumeration."""
    OneBufferPerPort = "OneBufferPerPort"
    NBuffersPerPort = "NBuffersPerPort"


class SchedulerType(Enum):
    """Packet scheduler type enumeration."""
    RoundRobin = "RoundRobin"
    iSLIP = "iSLIP"
    EDRRM = "EDRRM"


class TelemetryType(Enum):
    """Telemetry module type enumeration."""
    CMS = "CMS"
    HLL = "HLL"


@dataclass
class TelemetryConfig:
    """Configuration for a telemetry module."""
    type: TelemetryType
    params: Dict[str, int] = field(default_factory=dict)
    condition_threshold: int = 0
    ecn_delay_ns: float = 0.0


@dataclass
class TelemetryTask:
    """Field-aware telemetry task with bound field, derived dimensions, and resource estimates.

    Maps to C++ TelemetryTask in spac_builder.hpp.
    Carries enough information to drive both simulation (field binding) and DSE (resource estimation).
    """
    type: TelemetryType
    bound_field: str = ""
    key_width: int = 0
    error_bound: float = 0.01
    confidence: float = 0.05
    acc: int = -1
    bypass: int = -1
    width: int = 0
    depth: int = 0
    index_bits: int = 0
    is_composite: bool = False
    condition_threshold: int = 0
    ecn_delay_ns: float = 0.0

    def derive_dimensions(self, target_clock_mhz: float = 100.0) -> None:
        """Derive hardware dimensions from error bounds and target clock, populating width/depth/index_bits.
        Only derives if dimensions are not already set (i.e. = 0)."""
        import math
        if self.type == TelemetryType.CMS:
            if self.width <= 0:
                self.width = max(64, int(math.ceil(math.exp(1.0) / self.error_bound)))
            if self.depth <= 0:
                self.depth = max(2, int(math.ceil(math.log(1.0 / self.confidence))))
            if self.acc < 0:
                self.acc = 4 if target_clock_mhz >= 178.0 else 8
            if self.bypass < 0:
                self.bypass = 4
        elif self.type == TelemetryType.HLL:
            if self.index_bits <= 0:
                m = int(pow(1.04 / self.error_bound, 2))
                self.index_bits = max(4, int(math.ceil(math.log2(m))))
            if self.bypass < 0:
                self.bypass = 4

    def estimate_resources(self) -> Dict[str, int]:
        """Estimate FPGA resources for this task using calibrated synthesis data."""
        from config import TelemetryResourceEstimator
        if self.type == TelemetryType.CMS:
            return TelemetryResourceEstimator.estimate_cms(
                D=self.depth if self.depth > 0 else 4,
                W=self.width if self.width > 0 else 256,
                ACC=self.acc, KEY_BITS=self.key_width if self.key_width > 0 else 5)
        elif self.type == TelemetryType.HLL:
            return TelemetryResourceEstimator.estimate_hll(
                INDEX_BITS=self.index_bits if self.index_bits > 0 else 9,
                BYPASS=self.bypass,
                KEY_BITS=self.key_width if self.key_width > 0 else 32)
        return {}

    @classmethod
    def from_telemetry_config(cls, cfg: TelemetryConfig) -> 'TelemetryTask':
        """Convert bare TelemetryConfig to field-aware TelemetryTask."""
        task = cls(type=cfg.type)
        if cfg.type == TelemetryType.CMS:
            task.width = cfg.params.get('width', 0)
            task.depth = cfg.params.get('depth', 0)
            task.acc = getattr(cfg, 'acc', 4)
            task.bypass = getattr(cfg, 'bypass', 4)
            task.key_width = getattr(cfg, 'key_width', 0)
            task.bound_field = getattr(cfg, 'key_name', '')
            task.condition_threshold = getattr(cfg, 'condition_threshold', 0)
            task.ecn_delay_ns = getattr(cfg, 'ecn_delay_ns', 0.0)
        elif cfg.type == TelemetryType.HLL:
            task.index_bits = cfg.params.get('index_bits', 0)
            task.bypass = getattr(cfg, 'bypass', 4)
            task.key_width = getattr(cfg, 'key_width', 0)
            task.bound_field = getattr(cfg, 'key_name', '')
            task.condition_threshold = getattr(cfg, 'condition_threshold', 0)
            task.ecn_delay_ns = getattr(cfg, 'ecn_delay_ns', 0.0)
        return task


@dataclass
class SwitchConfig:
    """
    Network switch configuration parameters.
    
    Supports HLS-based timing constraints with configurable:
    - Hash module: FullLookupTable or MultiBankHash
    - Buffer organization: OneBufferPerPort or NBuffersPerPort
    - Scheduler: RoundRobin or iSLIP
    
    Buffer configuration supports two modes:
    - OneBufferPerPort: 
      - global_voq_size: single shared buffer size for all output ports
      - voq_sizes: list of N sizes, voq_sizes[i] = buffer size for output port i
      
    - NBuffersPerPort: (src,dst) pair based queues
      - global_voq_size: single size per (src,dst) queue
      - voq_sizes: list of N*N sizes, voq_sizes[s*N+d] = buffer size from src s to dst d
      - Note: queues where src==dst are unused (zero size)
    """
    

    num_ports: int = 8
    addr_length: int = 4
    hash_bits: int = 7
    axis_data_width: int = 512
    

    hash_module_type: HashModuleType = HashModuleType.FullLookupTable
    buffer_type: BufferType = BufferType.OneBufferPerPort
    scheduler_type: SchedulerType = SchedulerType.iSLIP
    

    telemetry_configs: List[TelemetryConfig] = field(default_factory=list)
    telemetry_tasks: List[TelemetryTask] = field(default_factory=list)
    

    max_queue_depth_log: int = 3
    max_queue_depth: int = 8
    



    global_voq_size: int = 4096
    




    voq_sizes: Optional[List[int]] = None
    

    shared_memory_size: int = -1
    

    clock_frequency_mhz: float = 200.0
    simulation_time_ns: float = 1000000.0
    

    max_retries: int = 10
    backoff_base_delay_cycles: int = 10
    backoff_max_delay_cycles: int = 1000
    

    enable_statistics: bool = True
    statistics_interval_cycles: int = 1000
    
    def get_voq_size(self, src_port: int = 0, dst_port: int = 0) -> int:
        """
        Get VOQ size for a specific port or port pair.
        
        Args:
            src_port: Source port (used for NBuffersPerPort buffer type)
            dst_port: Destination port
            
        Returns:
            VOQ size in bytes
        """
        if self.voq_sizes is not None:
            if self.buffer_type == BufferType.OneBufferPerPort:
                # OneBufferPerPort: index by destination port only
                if dst_port < len(self.voq_sizes):
                    return self.voq_sizes[dst_port]
            else:
                # NBuffersPerPort: index by (src, dst) pair
                idx = src_port * self.num_ports + dst_port
                if idx < len(self.voq_sizes):
                    return self.voq_sizes[idx]
        
        return self.global_voq_size
    
    def get_total_buffer_size(self) -> int:
        """
        Calculate total buffer memory required.
        
        Returns:
            Total buffer size in bytes
        """
        if self.voq_sizes is not None:
            return sum(self.voq_sizes)
        
        if self.buffer_type == BufferType.OneBufferPerPort:
            # OneBufferPerPort: N queues
            return self.global_voq_size * self.num_ports
        else:
            # NBuffersPerPort: N×(N-1) queues (excluding src==dst)
            return self.global_voq_size * self.num_ports * (self.num_ports - 1)
    
    def validate_voq_sizes(self) -> bool:
        """
        Validate VOQ sizes configuration.
        
        Returns:
            True: Configuration is valid
            False: Configuration is invalid (size mismatch or negative sizes)
        """
        if self.voq_sizes is None:
            return True

        expected_length = self.num_ports if self.buffer_type == BufferType.OneBufferPerPort \
                          else self.num_ports * self.num_ports
        
        if len(self.voq_sizes) != expected_length:
            return False
        
        # Check for negative sizes
        if any(size < 0 for size in self.voq_sizes):
            return False
        
        return True

    def get_telemetry_tasks(self) -> 'List[TelemetryTask]':
        """Return telemetry tasks, converting from configs if tasks list is empty."""
        if self.telemetry_tasks:
            return self.telemetry_tasks
        return [TelemetryTask.from_telemetry_config(cfg) for cfg in self.telemetry_configs]


def load_config(config_path: str) -> SwitchConfig:
    """
    Load switch configuration from YAML file.
    
    Args:
        config_path: Path to configuration YAML file
        
    Returns:
        SwitchConfig object
    """
    with open(config_path, 'r') as f:
        config_dict = yaml.safe_load(f)
    
    # Convert string enum values to enum instances
    enum_mappings = {
        'hash_module_type': HashModuleType,
        'buffer_type': BufferType,
        'scheduler_type': SchedulerType
    }
    for key, enum_class in enum_mappings.items():
        if key in config_dict:
            config_dict[key] = enum_class(config_dict[key])
    
    # Convert max_queue_depth_log to max_queue_depth
    if 'max_queue_depth_log' in config_dict:
        config_dict['max_queue_depth'] = 1 << config_dict['max_queue_depth_log']
    
    # Handle voq_sizes configuration (list or dict)
    if 'voq_sizes' in config_dict:
        voq_sizes_raw = config_dict['voq_sizes']
        if isinstance(voq_sizes_raw, list):
            config_dict['voq_sizes'] = voq_sizes_raw
        elif isinstance(voq_sizes_raw, dict):
            # Expand dict to list with default values
            num_ports = config_dict.get('num_ports', 8)
            buffer_type = config_dict.get('buffer_type', BufferType.OneBufferPerPort)
            
            if buffer_type == BufferType.OneBufferPerPort:
                expected_len = num_ports
            else:
                expected_len = num_ports * num_ports
            
            # Initialize with global size, then override specified indices
            default_size = config_dict.get('global_voq_size', 4096)
            voq_sizes_list = [default_size] * expected_len
            
            for key, value in voq_sizes_raw.items():
                idx = int(key)
                if 0 <= idx < expected_len:
                    voq_sizes_list[idx] = value
            
            config_dict['voq_sizes'] = voq_sizes_list
    
    # Handle shared_memory_size (legacy)
    if 'shared_memory_size' in config_dict and config_dict['shared_memory_size'] > 0:
        # If global_voq_size not set, calculate from shared memory
        if 'global_voq_size' not in config_dict or config_dict.get('global_voq_size', 0) <= 0:
            buffer_type = config_dict.get('buffer_type', BufferType.OneBufferPerPort)
            num_ports = config_dict.get('num_ports', 8)
            
            if buffer_type == BufferType.OneBufferPerPort:
                # Shared memory = sum of all per-port buffers
                config_dict['global_voq_size'] = config_dict['shared_memory_size']
            else:
                # Shared memory = sum of all (src,dst) buffers
                config_dict['global_voq_size'] = config_dict['shared_memory_size'] // (num_ports * num_ports)
    
    return SwitchConfig(**config_dict)


def create_default_config() -> SwitchConfig:
    """Create a default switch configuration."""
    return SwitchConfig()


def save_config(config: SwitchConfig, config_path: str):
    """
    Save switch configuration to YAML file.
    
    Args:
        config: SwitchConfig object to save
        config_path: Output YAML file path
    """
    config_dict = {
        'num_ports': config.num_ports,
        'addr_length': config.addr_length,
        'hash_bits': config.hash_bits,
        'axis_data_width': config.axis_data_width,
        'hash_module_type': config.hash_module_type.value,
        'buffer_type': config.buffer_type.value,
        'scheduler_type': config.scheduler_type.value,
        'max_queue_depth_log': config.max_queue_depth_log,
        'max_queue_depth': config.max_queue_depth,
        'clock_frequency_mhz': config.clock_frequency_mhz,
        'simulation_time_ns': config.simulation_time_ns,
        'global_voq_size': config.global_voq_size,
        'max_retries': config.max_retries,
        'backoff_base_delay_cycles': config.backoff_base_delay_cycles,
        'backoff_max_delay_cycles': config.backoff_max_delay_cycles,
        'enable_statistics': config.enable_statistics,
        'statistics_interval_cycles': config.statistics_interval_cycles
    }
    
    if config.voq_sizes:
        config_dict['voq_sizes'] = config.voq_sizes
    
    with open(config_path, 'w') as f:
        yaml.dump(config_dict, f, default_flow_style=False, sort_keys=False)


class LatencyEstimator:
    """
    Latency and initiation interval (II) estimation based on HLS implementation.
    
    Provides timing models derived from estimation.txt HLS synthesis estimates.
    Enables accurate cycle-accurate simulation of pipeline constraints.
    """
    
    @staticmethod
    def estimate_rx_latency(num_ports: int) -> int:
        """
        RX engine latency (fixed).
        
        From estimation.txt: Latency = 2 cycles
        """
        return 2
    
    @staticmethod
    def estimate_rx_ii(num_ports: int) -> int:
        """
        RX engine initiation interval (can accept new packet every cycle).
        
        From estimation.txt: II = 1 cycle
        """
        return 1
    
    @staticmethod
    def estimate_hash_latency(hash_type: HashModuleType, num_ports: int, hash_bits: int = 7) -> int:
        """
        Hash module latency depends on type.
        
        From estimation.txt:
        - FullLookupTable: Latency ≈ ceil(N/2) + 1 cycles
        - MultiBankHash: Latency ≈ max(4, N+2) cycles
        """
        if hash_type == HashModuleType.FullLookupTable:
            return (num_ports + 1) // 2 + 1  # ceil(N/2) + 1
        else:
            return max(4, num_ports + 2)
    
    @staticmethod
    def estimate_hash_ii(hash_type: HashModuleType) -> int:
        """
        Hash module initiation interval.
        
        From estimation.txt:
        - FullLookupTable: II = 1 cycle
        - MultiBankHash: II = 3 cycles
        """
        return 1 if hash_type == HashModuleType.FullLookupTable else 3
    
    @staticmethod
    def estimate_scheduler_latency(scheduler_type: SchedulerType, buffer_type: BufferType,
                                   num_ports: int, queue_depth_log: int = 3) -> int:
        """
        Scheduler latency depends on type.
        
        From estimation.txt:
        - iSLIP: Latency ≈ 0.679·N + 6.5 cycles
        - RoundRobin (nb1p): Latency ≈ 0.679·N + 3.5 cycles
        """
        base_latency = 6.5 if scheduler_type == SchedulerType.iSLIP else 3.5
        return int(0.679 * num_ports + base_latency)
    
    @staticmethod
    def estimate_scheduler_ii(scheduler_type: SchedulerType) -> int:
        """
        Scheduler initiation interval.
        
        From estimation.txt:
        - iSLIP: II = 4 cycles (parallel processing of 4 iterations)
        - EDRRM: II = 1 cycle (simplified matching)
        - RoundRobin: II = 1 cycle (simple sequential)
        """
        if scheduler_type == SchedulerType.iSLIP:
            return 4
        return 1


    @staticmethod
    def estimate_telemetry_latency(telemetry_type: TelemetryType) -> int:
        """Telemetry module latency from HLS synthesis (XCU26, 100 MHz)."""
        if telemetry_type == TelemetryType.CMS:
            return 6  # CMS II=2, Lat=6 @ KEY_BITS<=16. Falls to Lat=3 @ KEY_BITS=32
        elif telemetry_type == TelemetryType.HLL:
            return 5  # HLL II=2, Lat=5 (INDEX_BITS>=7)
        return 1
    
    @staticmethod
    def estimate_telemetry_ii(telemetry_type: TelemetryType) -> int:
        """Telemetry module II from HLS synthesis."""
        if telemetry_type == TelemetryType.CMS:
            return 2  # CMS: structural II=2 (BRAM T2P port limit)
        elif telemetry_type == TelemetryType.HLL:
            return 2  # HLL: structural II=2 (BRAM T2P port limit)
        return 1


class TelemetryResourceEstimator:
    """Calibrated telemetry resource models from Vitis HLS synthesis (XCU26, 10 ns).
    
    CMS: piecewise-linear over D (2/4/8), W (64/256/1024), ACC (2/4/8/16), KEY_BITS (5-32).
    HLL: piecewise over INDEX_BITS (6-12), BYPASS (2/4/8), KEY_BITS (8-128).
    """
    
    # CMS base table: (D, W, ACC) -> (BRAM, DSP, FF, LUT, Fmax_MHz, II, Lat)
    _CMS_BASE = {
        (2, 64, 4):  (3, 2, 1603, 2582, 177.8, 2, 6),
        (2, 64, 8):  (3, 2, 1880, 3215, 148.6, 2, 6),
        (2, 256, 4): (3, 2, 1651, 2642, 177.8, 2, 6),
        (2, 256, 8): (3, 2, 1928, 3275, 148.6, 2, 6),
        (2, 1024, 4):(6, 2, 1685, 2666, 177.7, 2, 6),
        (2, 1024, 8):(6, 2, 1962, 3299, 148.5, 2, 6),
        (4, 64, 4):  (5, 6, 2773, 4621, 177.8, 2, 6),
        (4, 64, 8):  (5, 6, 3050, 5254, 148.6, 2, 6),
        (4, 256, 2): (5, 6, 2717, 4401, 184.3, 2, 6),
        (4, 256, 4): (5, 6, 2857, 4713, 177.8, 2, 6),
        (4, 256, 8): (5, 6, 3134, 5346, 148.6, 2, 6),
        (4, 1024, 4):(10,6, 2932, 4769, 177.7, 2, 6),
        (4, 1024, 8):(10,6, 3209, 5402, 148.5, 2, 6),
        (8, 64, 4):  (12,8, 4466, 8079, 101.5, 2, 6),
        (8, 64, 8):  (12,8, 4869, 8969, 101.5, 2, 6),
        (8, 256, 4): (12,8, 4610, 8307, 101.5, 2, 6),
        (8, 256, 8): (12,8, 5029, 9197, 101.5, 2, 6),
        (8, 1024, 4):(24,8, 4721, 8395, 101.5, 2, 6),
        (8, 1024, 8):(24,8, 5155, 9285, 101.5, 2, 6),
    }
    
    # KEY_BITS=32 data: (D, W, ACC) -> (BRAM, DSP, FF, LUT, Fmax_MHz, II, Lat)
    _CMS_KW32 = {
        (2, 64, 4): (4, 0, 1350, 4008, 150.2, 2, 3),
        (4, 256, 4): (8, 0, 2085, 7624, 149.6, 2, 3),
        (4, 256, 8): (8, 0, 2469, 8298, 146.1, 2, 3),
        (8, 1024, 4): (32, 0, 3745, 14424, 97.3, 2, 3),
    }
    
    @classmethod
    def estimate_cms(cls, D: int = 4, W: int = 256, ACC: int = 4,
                     KEY_BITS: int = 5) -> Dict[str, int]:
        """Estimate CMS resources."""
        if KEY_BITS >= 32:
            kw_key = (D, W, ACC)
            if kw_key in cls._CMS_KW32:
                b, dsp, ff, lut, fm, ii, lat = cls._CMS_KW32[kw_key]
                return {"BRAM": b, "DSP": dsp, "FF": ff, "LUT": lut,
                        "Fmax_MHz": fm, "II": ii, "Latency": lat}
            # Fallback: scale baseline estimate
            brat = 1.35
            lrat = 1.62
            frat = 0.73
        
        base_key = (D, W, ACC)
        if base_key in cls._CMS_BASE:
            b, dsp, ff, lut, fm, ii, lat = cls._CMS_BASE[base_key]
        else:
            b = int(D * 1.5 * (2 if W >= 1024 else 1))
            dsp = 8 if D >= 8 else (6 if D >= 4 else 2)
            ff = int(0.25 * D * W + 2700)
            lut = int(0.45 * D * W + 4247)
            fm = 101.5 if D >= 8 else 177.8
            ii, lat = 2, 6
        
        if KEY_BITS >= 32:
            lut = int(lut * lrat)
            ff  = int(ff * frat)
            b   = int(b * brat + 0.999)  # round up
            dsp = 0
            fm = min(fm, 150)
            lat = 3
        
        return {"BRAM": b, "DSP": dsp, "FF": ff, "LUT": lut,
                "Fmax_MHz": fm, "II": ii, "Latency": lat}
    
    @classmethod
    def estimate_hll(cls, INDEX_BITS: int = 9, BYPASS: int = 4,
                     KEY_BITS: int = 32) -> Dict[str, int]:
        """Estimate HLL resources."""
        if INDEX_BITS <= 6:
            return {"BRAM": 0, "DSP": 16, "FF": 646, "LUT": 5068,
                    "Fmax_MHz": 51.3, "II": 1, "Latency": 1}
        
        if INDEX_BITS <= 8:
            bram = 0
        elif INDEX_BITS <= 11:
            bram = 2
        else:
            bram = 4
        
        dsp = 16
        
        if BYPASS == 2:
            base_lut, base_ff = 1587, 607
        elif BYPASS == 8:
            base_lut, base_ff = 2582, 1010
        else:
            base_lut, base_ff = 2034, 790
        
        return {"BRAM": bram, "DSP": dsp, "FF": base_ff, "LUT": base_lut,
                "Fmax_MHz": 136.0, "II": 2, "Latency": 5}

class BusBandwidthModel:
    """
    Data bus bandwidth and transfer time calculations.
    
    Models packet transfer over fixed-width data bus.
    Accounts for packet size and bus width to calculate transfer cycles.
    """
    
    @staticmethod
    def calculate_transfer_cycles(packet_size_bytes: int, bus_width_bits: int) -> int:
        """
        Calculate cycles needed to transfer packet over bus.
        
        Args:
            packet_size_bytes: Packet size in bytes (includes header and body)
            bus_width_bits: Data bus width in bits (default 512)
            
        Returns:
            Transfer cycles (minimum 1)
            
        Formula:
            cycles = ceil(packet_size_bytes * 8 / bus_width_bits)
        """
        import math
        packet_size_bits = packet_size_bytes * 8
        return max(1, math.ceil(packet_size_bits / bus_width_bits))
    
    @staticmethod
    def calculate_bus_bandwidth_gbps(bus_width_bits: int, clock_freq_mhz: float) -> float:
        """
        Calculate bus bandwidth in Gbps.
        
        Args:
            bus_width_bits: Bus width in bits
            clock_freq_mhz: Clock frequency in MHz
            
        Returns:
            Bandwidth in Gbps
        """
        return (bus_width_bits * clock_freq_mhz) / 1000.0
    
    @staticmethod
    def can_achieve_line_rate(packet_transfer_cycles: int, decision_latency_cycles: int,
                              decision_ii: int) -> bool:
        """
        Check if design can achieve line rate.
        
        Line rate is achievable when scheduling decision completes before
        or at the same time as packet transfer, accounting for II constraints.
        
        Args:
            packet_transfer_cycles: Cycles to transfer one packet
            decision_latency_cycles: Latency of scheduling decision
            decision_ii: Initiation interval of scheduler
            
        Returns:
            True: Can achieve line rate
            False: Cannot sustain line rate
            
        Note:
            - If decision_ii <= packet_transfer_cycles, line rate is achievable
            - Scheduling latency less critical when II amortized over transfer time
        """
        # Line rate achievable when scheduler II fits within transfer time
        return decision_ii <= packet_transfer_cycles

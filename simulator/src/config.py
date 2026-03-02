import yaml
from enum import Enum
from typing import Dict, Optional, List, Union
from dataclasses import dataclass, field
class HashModuleType(Enum):
    
    MultiBankHash = "MultiBankHash"
    FullLookupTable = "FullLookupTable"
class BufferType(Enum):
    
    OneBufferPerPort = "OneBufferPerPort"
    NBuffersPerPort = "NBuffersPerPort"
class SchedulerType(Enum):
    
    RoundRobin = "RoundRobin"
    iSLIP = "iSLIP"
@dataclass
class SwitchConfig:
    
    
    num_ports: int = 8
    addr_length: int = 4
    hash_bits: int = 7
    axis_data_width: int = 512
    
    hash_module_type: HashModuleType = HashModuleType.FullLookupTable
    buffer_type: BufferType = BufferType.OneBufferPerPort
    scheduler_type: SchedulerType = SchedulerType.iSLIP
    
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
        
        if self.voq_sizes is not None:
            if self.buffer_type == BufferType.OneBufferPerPort:
                if dst_port < len(self.voq_sizes):
                    return self.voq_sizes[dst_port]
            else:
                idx = src_port * self.num_ports + dst_port
                if idx < len(self.voq_sizes):
                    return self.voq_sizes[idx]
        
        return self.global_voq_size
    
    def get_total_buffer_size(self) -> int:
        
        if self.voq_sizes is not None:
            return sum(self.voq_sizes)
        
        if self.buffer_type == BufferType.OneBufferPerPort:
            return self.global_voq_size * self.num_ports
        else:
            return self.global_voq_size * self.num_ports * (self.num_ports - 1)
    
    def validate_voq_sizes(self) -> bool:
        
        if self.voq_sizes is None:
            return True
        
        expected_length = self.num_ports if self.buffer_type == BufferType.OneBufferPerPort \
                          else self.num_ports * self.num_ports
        
        if len(self.voq_sizes) != expected_length:
            return False
        
        if any(size < 0 for size in self.voq_sizes):
            return False
        
        return True
def load_config(config_path: str) -> SwitchConfig:
    
    with open(config_path, 'r') as f:
        config_dict = yaml.safe_load(f)
    
    enum_mappings = {
        'hash_module_type': HashModuleType,
        'buffer_type': BufferType,
        'scheduler_type': SchedulerType
    }
    for key, enum_class in enum_mappings.items():
        if key in config_dict:
            config_dict[key] = enum_class(config_dict[key])
    
    if 'max_queue_depth_log' in config_dict:
        config_dict['max_queue_depth'] = 1 << config_dict['max_queue_depth_log']
    
    if 'voq_sizes' in config_dict:
        voq_sizes_raw = config_dict['voq_sizes']
        if isinstance(voq_sizes_raw, list):
            config_dict['voq_sizes'] = voq_sizes_raw
        elif isinstance(voq_sizes_raw, dict):
            num_ports = config_dict.get('num_ports', 8)
            buffer_type = config_dict.get('buffer_type', BufferType.OneBufferPerPort)
            
            if buffer_type == BufferType.OneBufferPerPort:
                expected_len = num_ports
            else:
                expected_len = num_ports * num_ports
            
            default_size = config_dict.get('global_voq_size', 4096)
            voq_sizes_list = [default_size] * expected_len
            
            for key, value in voq_sizes_raw.items():
                idx = int(key)
                if 0 <= idx < expected_len:
                    voq_sizes_list[idx] = value
            
            config_dict['voq_sizes'] = voq_sizes_list
    
    if 'shared_memory_size' in config_dict and config_dict['shared_memory_size'] > 0:
        if 'global_voq_size' not in config_dict or config_dict.get('global_voq_size', 0) <= 0:
            buffer_type = config_dict.get('buffer_type', BufferType.OneBufferPerPort)
            num_ports = config_dict.get('num_ports', 8)
            
            if buffer_type == BufferType.OneBufferPerPort:
                config_dict['global_voq_size'] = config_dict['shared_memory_size']
            else:
                config_dict['global_voq_size'] = config_dict['shared_memory_size'] // (num_ports * num_ports)
    
    return SwitchConfig(**config_dict)
def create_default_config() -> SwitchConfig:
    
    return SwitchConfig()
def save_config(config: SwitchConfig, config_path: str):
    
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
    
    
    @staticmethod
    def estimate_rx_latency(num_ports: int) -> int:
        
        return 2
    
    @staticmethod
    def estimate_rx_ii(num_ports: int) -> int:
        
        return 1
    
    @staticmethod
    def estimate_hash_latency(hash_type: HashModuleType, num_ports: int, hash_bits: int = 7) -> int:
        
        if hash_type == HashModuleType.FullLookupTable:
            return (num_ports + 1) // 2 + 1
        else:
            return max(4, num_ports + 2)
    
    @staticmethod
    def estimate_hash_ii(hash_type: HashModuleType) -> int:
        
        return 1 if hash_type == HashModuleType.FullLookupTable else 3
    
    @staticmethod
    def estimate_scheduler_latency(scheduler_type: SchedulerType, buffer_type: BufferType,
                                   num_ports: int, queue_depth_log: int = 3) -> int:
        
        base_latency = 6.5 if scheduler_type == SchedulerType.iSLIP else 3.5
        return int(0.679 * num_ports + base_latency)
    
    @staticmethod
    def estimate_scheduler_ii(scheduler_type: SchedulerType) -> int:
        
        return 4 if scheduler_type == SchedulerType.iSLIP else 1
class BusBandwidthModel:
    
    
    @staticmethod
    def calculate_transfer_cycles(packet_size_bytes: int, bus_width_bits: int) -> int:
        
        import math
        packet_size_bits = packet_size_bytes * 8
        return max(1, math.ceil(packet_size_bits / bus_width_bits))
    
    @staticmethod
    def calculate_bus_bandwidth_gbps(bus_width_bits: int, clock_freq_mhz: float) -> float:
        
        return (bus_width_bits * clock_freq_mhz) / 1000.0
    
    @staticmethod
    def can_achieve_line_rate(packet_transfer_cycles: int, decision_latency_cycles: int,
                              decision_ii: int) -> bool:
        
        return decision_ii <= packet_transfer_cycles
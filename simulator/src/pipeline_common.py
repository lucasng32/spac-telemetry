from dataclasses import dataclass, field
from typing import Optional, Any, List
from enum import Enum
import math
class ModuleState(Enum):
    
    IDLE = "idle"
    RECEIVING = "receiving"
    PROCESSING = "processing"
    TRANSMITTING = "transmitting"
    WAITING_II = "waiting_ii"
    WAITING_OUTPUT = "waiting_output"
@dataclass
class TransferState:
    
    is_active: bool = False
    total_cycles: int = 0
    remaining_cycles: int = 0
    data_size_bytes: int = 0
    data: Any = None
    
    def start_transfer(self, data: Any, size_bytes: int, bus_width_bits: int):
        
        self.is_active = True
        self.data = data
        self.data_size_bytes = size_bytes
        self.total_cycles = max(1, math.ceil(size_bytes * 8 / bus_width_bits))
        self.remaining_cycles = self.total_cycles
    
    def tick(self) -> bool:
        
        if not self.is_active:
            return False
        
        self.remaining_cycles -= 1
        if self.remaining_cycles <= 0:
            self.is_active = False
            return True
        return False
    
    def reset(self):
        
        self.is_active = False
        self.total_cycles = 0
        self.remaining_cycles = 0
        self.data_size_bytes = 0
        self.data = None
@dataclass
class ModuleActivityStats:
    
    total_cycles: int = 0
    
    idle_cycles: int = 0
    receiving_cycles: int = 0
    processing_cycles: int = 0
    transmitting_cycles: int = 0
    waiting_ii_cycles: int = 0
    waiting_output_cycles: int = 0
    
    @property
    def active_cycles(self) -> int:
        
        return self.receiving_cycles + self.processing_cycles + self.transmitting_cycles
    
    @property 
    def busy_cycles(self) -> int:
        
        return self.active_cycles + self.waiting_ii_cycles + self.waiting_output_cycles
    
    def get_utilization(self) -> float:
        
        return self.active_cycles / max(1, self.total_cycles)
    
    def get_efficiency(self) -> float:
        
        return self.active_cycles / max(1, self.busy_cycles)
    
    def to_dict(self) -> dict:
        
        return {
            'total_cycles': self.total_cycles,
            'idle_cycles': self.idle_cycles,
            'receiving_cycles': self.receiving_cycles,
            'processing_cycles': self.processing_cycles,
            'transmitting_cycles': self.transmitting_cycles,
            'waiting_ii_cycles': self.waiting_ii_cycles,
            'waiting_output_cycles': self.waiting_output_cycles,
            'active_cycles': self.active_cycles,
            'busy_cycles': self.busy_cycles,
            'utilization': self.get_utilization(),
            'efficiency': self.get_efficiency(),
        }
    
    def reset(self):
        
        self.total_cycles = 0
        self.idle_cycles = 0
        self.receiving_cycles = 0
        self.processing_cycles = 0
        self.transmitting_cycles = 0
        self.waiting_ii_cycles = 0
        self.waiting_output_cycles = 0
@dataclass
class PipelineStageState:
    
    latency: int = 1
    ii: int = 1
    bus_width_bits: int = 512
    
    ii_counter: int = 0
    
    processing_counter: int = 0
    has_processing_data: bool = False
    processing_data: Any = None
    
    next_decision_ready: bool = False
    next_decision_data: Any = None
    
    input_transfer: TransferState = field(default_factory=TransferState)
    
    output_transfer: TransferState = field(default_factory=TransferState)
    
    output_ready: bool = False
    output_data: Any = None
    
    stats: ModuleActivityStats = field(default_factory=ModuleActivityStats)
    
    def can_accept_input(self) -> bool:
        
        return (self.ii_counter == 0 and 
                not self.input_transfer.is_active and
                not self.next_decision_ready)
    
    def can_output(self) -> bool:
        
        return self.output_ready and not self.output_transfer.is_active
    
    def start_input(self, data: Any, size_bytes: int):
        
        self.input_transfer.start_transfer(data, size_bytes, self.bus_width_bits)
        self.ii_counter = self.ii
    
    def start_output(self, data: Any, size_bytes: int):
        
        self.output_transfer.start_transfer(data, size_bytes, self.bus_width_bits)
        self.output_ready = False
        self.output_data = None
    
    def tick_ii(self):
        
        if self.ii_counter > 0:
            self.ii_counter -= 1
    
    def tick_processing(self) -> bool:
        
        if self.has_processing_data and self.processing_counter > 0:
            self.processing_counter -= 1
            if self.processing_counter == 0:
                return True
        return False
    
    def reset(self):
        
        self.ii_counter = 0
        self.processing_counter = 0
        self.has_processing_data = False
        self.processing_data = None
        self.next_decision_ready = False
        self.next_decision_data = None
        self.input_transfer.reset()
        self.output_transfer.reset()
        self.output_ready = False
        self.output_data = None
        self.stats.reset()
def calculate_transfer_cycles(size_bytes: int, bus_width_bits: int) -> int:
    
    return max(1, math.ceil(size_bytes * 8 / bus_width_bits))
def can_achieve_line_rate(transfer_cycles: int, module_ii: int) -> bool:
    
    return transfer_cycles >= module_ii
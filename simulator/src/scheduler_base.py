from abc import ABC, abstractmethod
from typing import List, Dict, Optional, Tuple, Set
import logging
import random
from .config import SwitchConfig, SchedulerType, BufferType, LatencyEstimator
from .buffer_voq import VOQBuffer, VOQEntry
logger = logging.getLogger(__name__)
class SchedulerMatch:
    
    
    def __init__(self, input_port: int, output_port: int, priority: int = 0):
        self.input_port = input_port
        self.output_port = output_port
        self.priority = priority
    
    def __repr__(self):
        return f"Match({self.input_port}->{self.output_port})"
class BaseScheduler(ABC):
    
    
    def __init__(self, config: SwitchConfig, voq_buffer: VOQBuffer):
        
        self.config = config
        self.voq_buffer = voq_buffer
        self.num_ports = config.num_ports
        
        self.latency = self._estimate_latency()
        
        self.output_busy: List[bool] = [False] * self.num_ports
        self.output_grants: List[Optional[int]] = [None] * self.num_ports
        
        self.backoff_counters: Dict[Tuple[int, int], int] = {}
        self.port_congestion: Dict[int, int] = {}
        
        self.current_cycle = 0
        self.total_scheduled = 0
        self.total_conflicts = 0
        self.cycles_with_scheduling = 0
    
    def _estimate_latency(self) -> int:
        
        return LatencyEstimator.estimate_scheduler_latency(
            self.config.scheduler_type,
            self.config.buffer_type,
            self.num_ports,
            self.config.max_queue_depth_log
        )
    
    def reset(self):
        
        self.current_cycle = 0
        self.output_busy = [False] * self.num_ports
        self.output_grants = [None] * self.num_ports
        self.backoff_counters.clear()
        self.port_congestion.clear()
        self.total_scheduled = 0
        self.total_conflicts = 0
        self.cycles_with_scheduling = 0
    
    @abstractmethod
    def schedule_cycle(self) -> List[SchedulerMatch]:
        
        pass
    
    def process_matches(self, matches: List[SchedulerMatch]) -> List[Tuple[int, VOQEntry]]:
        
        transmissions = []
        self.output_grants = [None] * self.num_ports
        
        for match in matches:
            in_port = match.input_port
            out_port = match.output_port
            
            if self.output_busy[out_port]:
                self.total_conflicts += 1
                continue
            
            backoff_key = (in_port, out_port)
            if backoff_key in self.backoff_counters:
                if self.backoff_counters[backoff_key] > 0:
                    self.backoff_counters[backoff_key] -= 1
                    continue
            
            packet = self.voq_buffer.dequeue_packet(in_port, out_port)
            if packet is None:
                continue
            
            self.output_busy[out_port] = True
            self.output_grants[out_port] = in_port
            
            transmissions.append((out_port, packet))
            self.total_scheduled += 1
            logger.debug(f"Scheduling: {match}, dst_port={packet.metadata.dst_port}")
        
        self._update_backoff()
        
        return transmissions
    
    def _update_backoff(self):
        
        expired = [k for k, v in self.backoff_counters.items() if v <= 0]
        for k in expired:
            del self.backoff_counters[k]
    
    def end_cycle(self):
        
        self.current_cycle += 1
        self.output_busy = [False] * self.num_ports
    
    def get_statistics(self) -> dict:
        
        total_decisions = self.total_scheduled + self.total_conflicts
        conflict_rate = self.total_conflicts / max(1, total_decisions)
        
        from .config import LatencyEstimator
        scheduler_ii = LatencyEstimator.estimate_scheduler_ii(self.config.scheduler_type)
        
        return {
            'scheduler_type': self.config.scheduler_type.value,
            'total_scheduled': self.total_scheduled,
            'total_conflicts': self.total_conflicts,
            'conflict_rate': conflict_rate,
            'latency_cycles': self.latency,
            'ii_cycles': scheduler_ii,
            'current_backoffs': len(self.backoff_counters),
            'cycles_with_scheduling': self.cycles_with_scheduling,
            'scheduling_rate': self.cycles_with_scheduling / max(1, self.current_cycle),
        }
class RoundRobinScheduler(BaseScheduler):
    
    
    def __init__(self, config: SwitchConfig, voq_buffer: VOQBuffer):
        super().__init__(config, voq_buffer)
        
        self.input_pointers: List[int] = [0] * self.num_ports
        self.output_pointer = 0
    
    def reset(self):
        super().reset()
        self.input_pointers = [0] * self.num_ports
        self.output_pointer = 0
    
    def schedule_cycle(self) -> List[SchedulerMatch]:
        
        matches = []
        
        for offset in range(self.num_ports):
            out_port = (self.output_pointer + offset) % self.num_ports
            
            if self.output_busy[out_port]:
                continue
            
            in_port = self._find_ready_input(out_port)
            if in_port is not None:
                matches.append(SchedulerMatch(in_port, out_port))
        
        self.output_pointer = (self.output_pointer + 1) % self.num_ports
        
        if matches:
            self.cycles_with_scheduling += 1
        
        return matches
    
    def _find_ready_input(self, output_port: int) -> Optional[int]:
        
        start = self.input_pointers[output_port]
        
        for offset in range(self.num_ports):
            in_port = (start + offset) % self.num_ports
            if self.voq_buffer.get_queue_length(in_port, output_port) > 0:
                self.input_pointers[output_port] = (in_port + 1) % self.num_ports
                return in_port
        
        return None
class iSLIPScheduler(BaseScheduler):
    
    
    def __init__(self, config: SwitchConfig, voq_buffer: VOQBuffer):
        super().__init__(config, voq_buffer)
        
        self.input_grants: List[Optional[int]] = [None] * self.num_ports
        self.max_iterations = 4
    
    def reset(self):
        super().reset()
        self.input_grants = [None] * self.num_ports
    
    def schedule_cycle(self) -> List[SchedulerMatch]:
        
        matches = []
        self.input_grants = [None] * self.num_ports
        
        for _ in range(self.max_iterations):
            iter_matches = self._islip_iteration()
            matches.extend(iter_matches)
            self._accept_matches(iter_matches)
            
            if len(matches) == self.num_ports:
                break
        
        if matches:
            self.cycles_with_scheduling += 1
        
        return matches
    
    def _islip_iteration(self) -> List[SchedulerMatch]:
        
        matches = []
        
        requests: List[Optional[int]] = [None] * self.num_ports
        for in_port in range(self.num_ports):
            if self.input_grants[in_port] is None:
                requests[in_port] = self._get_preferred_output(in_port)
        
        grants: List[Optional[int]] = [None] * self.num_ports
        for out_port in range(self.num_ports):
            if self.output_busy[out_port]:
                continue
            
            requesters = [i for i in range(self.num_ports) 
                          if requests[i] == out_port]
            if requesters:
                grants[out_port] = min(requesters)
        
        for in_port in range(self.num_ports):
            if self.input_grants[in_port] is None:
                for out_port in range(self.num_ports):
                    if grants[out_port] == in_port:
                        matches.append(SchedulerMatch(in_port, out_port))
                        break
        
        return matches
    
    def _get_preferred_output(self, input_port: int) -> Optional[int]:
        
        max_len = 0
        preferred = None
        
        for out_port in range(self.num_ports):
            length = self.voq_buffer.get_queue_length(input_port, out_port)
            if length > max_len:
                max_len = length
                preferred = out_port
        
        return preferred
    
    def _accept_matches(self, matches: List[SchedulerMatch]):
        
        for match in matches:
            self.input_grants[match.input_port] = match.output_port
def create_scheduler(config: SwitchConfig, voq_buffer: VOQBuffer) -> BaseScheduler:
    
    if config.scheduler_type == SchedulerType.RoundRobin:
        return RoundRobinScheduler(config, voq_buffer)
    elif config.scheduler_type == SchedulerType.iSLIP:
        return iSLIPScheduler(config, voq_buffer)
    else:
        raise ValueError(f"Unsupported scheduler type: {config.scheduler_type}")
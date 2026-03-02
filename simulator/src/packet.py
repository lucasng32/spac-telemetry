from dataclasses import dataclass
from typing import List, Optional
import math
@dataclass
class Metadata:
    
    src_addr: int
    dst_addr: int
    dst_port: int
    pkt_len: int
    broadcast: bool = False
    valid: bool = True
    
    def __post_init__(self):

        if self.dst_addr == -1:
            object.__setattr__(self, 'broadcast', True)
@dataclass
class AxisWord:
    
    data: int
    last: bool = False
    trace_id: Optional[int] = None
    
    def __post_init__(self):
        
        if not (0 <= self.data < 2**512):
            raise ValueError("Data must be a 512-bit value")
@dataclass
class Packet:
    
    metadata: Metadata
    payload: List[AxisWord]
    trace_id: Optional[int] = None
    arrival_time_ns: float = 0.0
    creation_time_ns: float = 0.0
    axis_data_width: int = 512
    
    @property
    def total_bytes(self) -> int:
        
        word_size_bytes = self.axis_data_width // 8
        return len(self.payload) * word_size_bytes
    
    @property
    def header_size(self) -> int:
        
        return 64 if self.payload else 0
    
    @property
    def body_size(self) -> int:
        
        return max(0, self.total_bytes - self.header_size)
    
    def get_axis_words(self) -> List[AxisWord]:
        
        return self.payload.copy()
    
    @classmethod
    def from_trace_entry(cls, time_ns: float, src_addr: int, dst_addr: int,
                         header_size: int, body_size: int, trace_id: int,
                         addr_length: int = 4, num_ports: int = 4,
                         axis_data_width: int = 512) -> 'Packet':
        
        word_size_bytes = axis_data_width // 8
        total_bytes = header_size + body_size
        num_words = max(1, math.ceil(total_bytes / word_size_bytes))
        is_broadcast = (dst_addr == -1)
        broadcast_bit = 1 if is_broadcast else 0
        payload = []
        for i in range(num_words):
            data = (broadcast_bit << 31) | \
                   ((trace_id & 0x7FFF) << 16) | \
                   ((src_addr & 0xF) << 12) | \
                   ((max(0, dst_addr) & 0xF) << 8) | \
                   (i & 0xFF)
            payload.append(AxisWord(data=data, last=(i == num_words - 1)))
        metadata = Metadata(
            src_addr=src_addr,
            dst_addr=dst_addr,
            dst_port=-1 if is_broadcast else dst_addr,
            pkt_len=total_bytes,
            broadcast=is_broadcast,
            valid=True
        )
        return cls(
            metadata=metadata,
            payload=payload,
            trace_id=trace_id,
            arrival_time_ns=time_ns,
            creation_time_ns=time_ns,
            axis_data_width=axis_data_width
        )
@dataclass
class TraceEntry:
    
    time_ns: float
    src_addr: int
    dst_addr: int
    header_size: int
    body_size: int
    trace_id: int
    
    @classmethod
    def from_csv_row(cls, row: List[str]) -> 'TraceEntry':
        
        if len(row) != 6:
            raise ValueError(f"Expected 6 columns, got {len(row)} columns")
        return cls(
            time_ns=float(row[0]),
            src_addr=int(row[1]),
            dst_addr=int(row[2]),
            header_size=int(row[3]),
            body_size=int(row[4]),
            trace_id=int(row[5])
        )
@dataclass  
class NetworkTopology:
    
    node_a: str
    port_a: int
    node_b: str
    port_b: int
    
    @classmethod
    def from_csv_row(cls, row: List[str]) -> 'NetworkTopology':
        
        if len(row) != 4:
            raise ValueError(f"Expected 4 columns, got {len(row)} columns")
        return cls(node_a=row[0], port_a=int(row[1]),
                   node_b=row[2], port_b=int(row[3]))
    
    @property
    def is_switch_to_switch(self) -> bool:
        
        return self.node_a.startswith('s') and self.node_b.startswith('s')
    
    @property
    def is_host_to_switch(self) -> bool:
        
        a_is_host = self.node_a.isdigit()
        b_is_host = self.node_b.isdigit()
        a_is_switch = self.node_a.startswith('s')
        b_is_switch = self.node_b.startswith('s')
        return (a_is_host and b_is_switch) or (b_is_host and a_is_switch)
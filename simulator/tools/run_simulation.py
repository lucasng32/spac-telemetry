#!/usr/bin/env python3
import sys
import json
import argparse
from pathlib import Path
from typing import Dict, Any, List, Optional
src_dir = Path(__file__).parent.parent / "src"
if str(src_dir) not in sys.path:
    sys.path.insert(0, str(src_dir))
from config import create_default_config, load_config, SwitchConfig, BufferType
from simulation import NetworkSimulator
def load_switch_config(config_file: str):
    
    if not Path(config_file).exists():
        raise FileNotFoundError(f"Configuration file not found: {config_file}")
    print(f"Loading switch configuration: {config_file}")
    config = load_config(config_file)
    
    if config.buffer_type == BufferType.OneBufferPerPort:
        print(f"   Buffer type: OneBufferPerPort (one shared queue per output port)")
        if config.voq_sizes:
            print(f"   Capacity per output port: {config.voq_sizes} bytes")
        else:
            print(f"   Global capacity: {config.global_voq_size} bytes/port")
    else:
        print(f"   Buffer type: NBuffersPerPort (one independent queue per src-dst pair)")
        if config.voq_sizes:
            total = sum(config.voq_sizes)
            print(f"   Total capacity: {total} bytes ({len(config.voq_sizes)} queues)")
        else:
            n = config.num_ports
            total = config.global_voq_size * n * (n - 1)
            print(f"   Global capacity: {config.global_voq_size} bytes/queue, total {total} bytes")
    
    return config
def load_topology(topology_file: str) -> str:
    
    if not Path(topology_file).exists():
        raise FileNotFoundError(f"Topology file not found: {topology_file}")
    print(f"Loading network topology: {topology_file}")
    return topology_file
def load_trace_file(trace_file: str) -> str:
    
    if not Path(trace_file).exists():
        raise FileNotFoundError(f"Trace file not found: {trace_file}")
    print(f"Loading traffic trace: {trace_file}")
    return trace_file
def print_buffer_statistics(stats: Dict[str, Any]):
    
    for switch_id, sw_stats in stats.get('switches', {}).items():
        buffer_stats = sw_stats.get('buffer', {})
        
        print(f"\n{switch_id} Buffer statistics:")
        print(f"   Type: {buffer_stats.get('buffer_type', 'Unknown')}")
        print(f"   Organization: {buffer_stats.get('organization', 'Unknown')}")
        print(f"   Successfully enqueued: {buffer_stats.get('total_enqueued', 0)}")
        print(f"   Dequeued: {buffer_stats.get('total_dequeued', 0)}")
        print(f"   Dropped packets: {buffer_stats.get('total_dropped', 0)} (overflow: {buffer_stats.get('total_dropped_overflow', 0)})")
        print(f"   Drop rate: {buffer_stats.get('drop_rate', 0)*100:.2f}%")
        print(f"   Peak usage: {buffer_stats.get('peak_memory_used', buffer_stats.get('peak_occupancy', 0))} bytes")
        
        peak_voq = buffer_stats.get('peak_voq_sizes', {})
        if peak_voq:
            print(f"   Peak VOQ distribution:")
            if buffer_stats.get('organization') == 'per_output_port':
                for dst, peak in peak_voq.items():
                    if peak > 0:
                        print(f"      dst_{dst}: {peak} bytes")
            else:
                for (src, dst), peak in peak_voq.items():
                    if peak > 0:
                        print(f"      {src}->{dst}: {peak} bytes")
def run_simulation(config_file: str, topology_file: str, trace_file: str,
                  max_time_ns: float = 100000.0, output_file: str = None,
                  voq_sizes: Optional[List[int]] = None) -> Dict[str, Any]:
    
    print("Starting network switch simulation")
    print("=" * 50)
    config = load_switch_config(config_file)
    
    if voq_sizes:
        config.voq_sizes = voq_sizes
        print(f"   Using command-line specified VOQ sizes: {voq_sizes}")
    sim = NetworkSimulator(config)
    topo_path = load_topology(topology_file)
    sim.load_topology(topo_path)
    trace_path = load_trace_file(trace_file)
    sim.schedule_packet_injection(trace_path)
    print(f"Running simulation (maximum time: {max_time_ns} ns)...")
    stats = sim.run_simulation(max_time_ns=max_time_ns)
    if output_file:
        print(f"Saving results to: {output_file}")
        
        def convert_for_json(obj):
            if isinstance(obj, dict):
                new_dict = {}
                for k, v in obj.items():
                    if isinstance(k, tuple):
                        new_key = f"{k[0]}_{k[1]}"
                    else:
                        new_key = k
                    new_dict[new_key] = convert_for_json(v)
                return new_dict
            elif isinstance(obj, list):
                return [convert_for_json(item) for item in obj]
            else:
                return obj
        
        json_stats = convert_for_json(stats)
        
        with open(output_file, 'w', encoding='utf-8') as f:
            json.dump(json_stats, f, indent=2, ensure_ascii=False)
    else:
        print("\nSimulation results summary:")
        network_stats = stats['network']
        print(f"  Completed packets: {network_stats['completed_packets']}")
        print(f"  Network throughput: {network_stats['network_throughput_gbps']:.2f} Gbps")
        print(f"  Average latency: {network_stats['avg_packet_latency_ns']:.2f} ns")
        print(f"  Average hops: {network_stats.get('avg_hops', 0):.2f}")
        print(f"  Last packet completion time: {network_stats.get('last_packet_completion_time_ns', 0):.2f} ns")
        print(f"  Number of switches: {stats['topology']['num_switches']}")
        print(f"  Number of hosts: {stats['topology']['num_hosts']}")
        
        print_buffer_statistics(stats)
    print("Simulation completed!")
    return stats
def create_examples_directory():
    
    examples_dir = Path(__file__).parent.parent / "examples"
    examples_dir.mkdir(exist_ok=True)
    (examples_dir / "switch_config").mkdir(exist_ok=True)
    (examples_dir / "topology").mkdir(exist_ok=True)
    (examples_dir / "trace").mkdir(exist_ok=True)
    print(f"Created examples directory: {examples_dir}")
    
    _create_example_configs(examples_dir)
def _create_example_configs(examples_dir: Path):
    
    from config import save_config, SwitchConfig, BufferType, HashModuleType, SchedulerType
    
    config_1b1p = SwitchConfig(
        num_ports=8,
        hash_module_type=HashModuleType.FullLookupTable,
        buffer_type=BufferType.OneBufferPerPort,
        scheduler_type=SchedulerType.iSLIP,
        global_voq_size=4096,
        axis_data_width=512,
        clock_frequency_mhz=250.0
    )
    save_config(config_1b1p, str(examples_dir / "switch_config" / "1b1p_8port.yaml"))
    
    config_nb1p = SwitchConfig(
        num_ports=8,
        hash_module_type=HashModuleType.FullLookupTable,
        buffer_type=BufferType.NBuffersPerPort,
        scheduler_type=SchedulerType.iSLIP,
        global_voq_size=1024,
        axis_data_width=512,
        clock_frequency_mhz=250.0
    )
    save_config(config_nb1p, str(examples_dir / "switch_config" / "nb1p_8port.yaml"))
    
    print("Example configuration files created")
def parse_voq_sizes(voq_sizes_str: str) -> List[int]:
    
    if not voq_sizes_str:
        return None
    
    try:
        sizes = [int(x.strip()) for x in voq_sizes_str.split(',')]
        return sizes
    except ValueError as e:
        raise ValueError(f"Unable to parse voq_sizes: {voq_sizes_str}, error: {e}")
def main():
    
    parser = argparse.ArgumentParser(
        description="Network switch simulation main entry point",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=
    )
    parser.add_argument('--config', '-c', required=True,
                       help='Switch architecture YAML configuration file path')
    parser.add_argument('--topology', '-t', required=True,
                       help='Network topology CSV file path')
    parser.add_argument('--trace', '-r', required=True,
                       help='Traffic trace CSV file path')
    parser.add_argument('--output', '-o',
                       help='JSON output file path (optional, prints summary if not specified)')
    parser.add_argument('--max-time', '-m', type=float, default=100000.0,
                       help='Maximum simulation time (nanoseconds, default 100000.0)')
    parser.add_argument('--voq-sizes', 
                       help='Size of each queue (comma-separated, e.g. "1024,2048,1024")')
    parser.add_argument('--create-examples', action='store_true',
                       help='Create example files and directory structure')
    args = parser.parse_args()
    try:
        if args.create_examples:
            create_examples_directory()
            print("Please run the script to create specific example files...")
            return 0
        voq_sizes = parse_voq_sizes(args.voq_sizes) if args.voq_sizes else None
        stats = run_simulation(
            config_file=args.config,
            topology_file=args.topology,
            trace_file=args.trace,
            max_time_ns=args.max_time,
            output_file=args.output,
            voq_sizes=voq_sizes
        )
        return 0
    except Exception as e:
        print(f"Simulation failed: {e}")
        import traceback
        traceback.print_exc()
        return 1
if __name__ == "__main__":
    sys.exit(main())
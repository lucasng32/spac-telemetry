#!/usr/bin/env python3
"""



"""

import sys
import json
from pathlib import Path

# Add src directory to Python path for imports
import sys
from pathlib import Path
src_dir = Path(__file__).parent.parent / "src"
if str(src_dir) not in sys.path:
    sys.path.insert(0, str(src_dir))

from config import create_default_config, SchedulerType, BufferType
from simulation import NetworkSimulator


def analyze_switch_performance(stats, switch_id):
""""""
#     print(f"\n🔍 交换机 {switch_id} 性能分析:")

    switch_stats = stats['switches'][switch_id]

#     print(f"  📊 基本指标:")
#     print(f"    吞吐量: {switch_stats['throughput_gbps']:.2f} Gbps")
#     print(f"    平均延迟: {switch_stats['average_latency_ns']:.2f} ns")
#     print(f"    丢包率: {switch_stats['drop_rate']:.4f}")
#     print(f"    总包数: {switch_stats['packets_received']} RX / {switch_stats['packets_transmitted']} TX")

    buffer_stats = switch_stats['buffer']
#     print(f"  🗂️ Buffer状态:")
#     print(f"    类型: {buffer_stats['buffer_type']}")
#     print(f"    利用率: {buffer_stats['overall_utilization']:.3f} (峰值: {buffer_stats['peak_utilization']:.3f})")
#     print(f"    平均队列长度: {buffer_stats['average_queue_length']:.2f}")
#     print(f"    HOL阻塞事件: {buffer_stats['hol_blocking_events']}")

    scheduler_stats = switch_stats['scheduler']
#     print(f"  📅 调度器性能:")
#     print(f"    算法: {scheduler_stats['scheduler_type']}")
#     print(f"    调度效率: {scheduler_stats['scheduling_efficiency']:.3f}")
#     print(f"    冲突率: {scheduler_stats['conflict_rate']:.3f}")
#     print(f"    公平性指数: {scheduler_stats['fairness_index']:.3f}")

    port_stats = switch_stats['port_statistics']
#     print(f"  🔌 端口利用率 (Top 4):")
    port_utilizations = [(port, data['utilization']) for port, data in port_stats.items()]
    port_utilizations.sort(key=lambda x: x[1], reverse=True)

    for port_id, utilization in port_utilizations[:4]:
        data = port_stats[port_id]
        status = "🔴" if utilization > 0.8 else "🟡" if utilization > 0.5 else "🟢"
        print(f"    {status} Port {port_id}: {utilization:.3f} ({data['packets_transmitted']} pkts)")


def analyze_network_topology(stats):
""""""
#     print(f"\n🌐 网络拓扑分析:")

    topology = stats['topology']
    network = stats['network']

#     print(f"  📈 拓扑信息:")
#     print(f"    类型: {topology['topology_type']}")
#     print(f"    交换机数: {topology['num_switches']}")
#     print(f"    主机数: {topology['num_hosts']}")
#     print(f"    链路数: {topology['num_links']}")

#     print(f"  🚀 网络性能:")
#     print(f"    总吞吐量: {network['network_throughput_gbps']:.2f} Gbps")
#     print(f"    平均延迟: {network['avg_packet_latency_ns']:.2f} ns")
#     print(f"    平均跳数: {network.get('avg_hops', 0):.2f}")
#     print(f"    完成包数: {network['completed_packets']}")

    if 'end_to_end_metrics' in network:
        e2e = network['end_to_end_metrics']
#         print(f"  ⏱️ 端到端延迟:")
#         print(f"    中位数: {e2e.get('median_flow_completion_time_ns', 0):.2f} ns")
#         print(f"    95分位: {e2e.get('p95_flow_completion_time_ns', 0):.2f} ns")
#         print(f"    99分位: {e2e.get('p99_flow_completion_time_ns', 0):.2f} ns")


def analyze_host_performance(stats):
""""""
#     print(f"\n🏠 主机性能分析:")

    hosts = stats['hosts']
#     print(f"  📋 主机统计 ({len(hosts)} 台主机):")

    host_throughput = [(hid, hstats['throughput_gbps']) for hid, hstats in hosts.items()]
    host_throughput.sort(key=lambda x: x[1], reverse=True)

    for host_id, throughput in host_throughput[:5]:  # Top 5
        hstats = hosts[host_id]
        loss_rate = hstats['loss_rate']
        status = "🔴" if loss_rate > 0.1 else "🟡" if loss_rate > 0.01 else "🟢"
        print(f"    {status} Host {host_id}: {throughput:.3f} Gbps, "
              f"={hstats['average_latency_ns']:.2f}ns, "
              f"={loss_rate:.4f}")


def compare_architectures(stats1, stats2, name1, name2):
""""""
#     print(f"\n⚖️ 架构对比: {name1} vs {name2}")

    network1 = stats1['network']
    network2 = stats2['network']

#     print(f"  📊 吞吐量对比:")
    print(f"    {name1}: {network1['network_throughput_gbps']:.2f} Gbps")
    print(f"    {name2}: {network2['network_throughput_gbps']:.2f} Gbps")

    throughput_diff = network2['network_throughput_gbps'] - network1['network_throughput_gbps']
    throughput_pct = (throughput_diff / network1['network_throughput_gbps']) * 100 if network1['network_throughput_gbps'] > 0 else 0
#     print(f"    差异: {throughput_diff:+.2f} Gbps ({throughput_pct:+.1f}%)")

#     print(f"  ⏱️ 延迟对比:")
    print(f"    {name1}: {network1['avg_packet_latency_ns']:.2f} ns")
    print(f"    {name2}: {network2['avg_packet_latency_ns']:.2f} ns")

    latency_diff = network2['avg_packet_latency_ns'] - network1['avg_packet_latency_ns']
    latency_pct = (latency_diff / network1['avg_packet_latency_ns']) * 100 if network1['avg_packet_latency_ns'] > 0 else 0
#     print(f"    差异: {latency_diff:+.2f} ns ({latency_pct:+.1f}%)")


def main():
""""""
#     print("🚀 增强统计信息演示")
    print("=" * 50)

#     print("\n🏗️ 测试架构1: 单交换机 (8端口, iSLIP调度器)")
    config1 = create_default_config()
    config1.num_ports = 8
    config1.scheduler_type = SchedulerType.iSLIP
    config1.buffer_type = BufferType.NBuffersPerPort

    sim1 = NetworkSimulator(config1)
    sim1.load_topology(str(Path(__file__).parent / "topology" / "single_switch_8hosts.csv"))
    stats1 = sim1.run_simulation(max_time_ns=100000.0)

    analyze_switch_performance(stats1, 'switch_0')
    analyze_network_topology(stats1)
    analyze_host_performance(stats1)

#     print("\n🏗️ 测试架构2: 多交换机叶脊架构 (3交换机, iSLIP调度器)")
    config2 = create_default_config()
    config2.num_ports = 4
    config2.scheduler_type = SchedulerType.iSLIP

    sim2 = NetworkSimulator(config2)
    sim2.load_topology(str(Path(__file__).parent / "topology" / "ring_8hosts.csv"))
    stats2 = sim2.run_simulation(max_time_ns=50000.0)

    for switch_id in stats2['switches']:
        analyze_switch_performance(stats2, switch_id)

    analyze_network_topology(stats2)
    analyze_host_performance(stats2)

    compare_architectures(stats1, stats2, "", "")

    with open('architecture_comparison.json', 'w') as f:
        json.dump({
            'single_switch': stats1,
            'multi_switch_leaf_spine': stats2
        }, f, indent=2)

#     print("\n💾 详细统计已保存到: architecture_comparison.json")
#     print("\n🎯 实验结论:")
#     print("• 多交换机架构提供更好的可扩展性和负载均衡")
#     print("• 单交换机延迟较低但容易出现瓶颈")
#     print("• Buffer利用率反映网络拥塞模式")
#     print("• 调度算法效率直接影响整体性能")
#     print("• 端口级统计帮助识别性能瓶颈")

#     print("\n✅ 演示完成！")


if __name__ == "__main__":
    main()
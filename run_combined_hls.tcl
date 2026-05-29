open_project Combined -reset
set_top switch_top
set CFLAGS "-I. -I./include -I./cms -I./hll"
add_files ./src/rx_engine.cpp -cflags $CFLAGS
add_files ./src/hash_engine.cpp -cflags $CFLAGS
add_files ./src/scheduler_nb1p_iSLIP.cpp -cflags $CFLAGS
add_files ./src/scheduler_nb1p_RoundRobin.cpp -cflags $CFLAGS
add_files ./src/scheduler_nb1p_EDRRM.cpp -cflags $CFLAGS
add_files ./src/scheduler_1b1p_iSLIP.cpp -cflags $CFLAGS
add_files ./src/scheduler_1b1p_RoundRobin.cpp -cflags $CFLAGS
add_files ./src/switch_top.cpp -cflags $CFLAGS
add_files -tb ./tests/combined_tb.cpp -cflags $CFLAGS
open_solution "solution" -flow_target vitis
set_part {xcu26-vsva1365-2LV-e}
create_clock -period 10 -name default
config_compile -name_max_length 256
config_interface -m_axi_addr64
config_dataflow -scalar_fifo_depth 8
csim_design
csynth_design
cosim_design -rtl verilog -tool xsim -trace_level port -wave_debug
exit

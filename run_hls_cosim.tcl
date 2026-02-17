# commands to run:
# source /mnt/ccnas2/bdp/opt/Xilinx/Vitis/2022.1/settings64.sh
# vitis_hls -i 
# vitis_hls -f run_hls_cosim.tcl

set CFLAGS_SYNTH "-I. -I./include"
set CFLAGS_TB    "-I. -I./include"

# open_project -reset Experiment
open_project Experiment
set_top switch_top

add_files ./src/hash_engine.cpp             -cflags $CFLAGS_SYNTH
add_files ./src/rx_engine.cpp               -cflags $CFLAGS_SYNTH
add_files ./src/scheduler_1b1p_RoundRobin.cpp -cflags $CFLAGS_SYNTH
add_files ./src/scheduler_nb1p_RoundRobin.cpp -cflags $CFLAGS_SYNTH
add_files ./src/scheduler_1b1p_iSLIP.cpp    -cflags $CFLAGS_SYNTH
add_files ./src/scheduler_nb1p_iSLIP.cpp    -cflags $CFLAGS_SYNTH
add_files ./src/scheduler_nb1p_EDRRM.cpp    -cflags $CFLAGS_SYNTH
add_files ./src/switch_top.cpp              -cflags $CFLAGS_SYNTH
add_files -tb ./tests/simple_tb.cpp         -cflags $CFLAGS_TB
# add_files ./src/scheduler_RTL.cpp -cflags "-I./include"
# add_files -blackbox ./src/switch_iq_voq_bb_wrapper.json -cflags "-I./include"
open_solution "solution"
set_part {xcu26-vsva1365-2LV-e}
create_clock -period 10 -name default
# csynth_design
cosim_design -rtl verilog -tool auto -trace_level all
exit
open_project Integrated_Profile -reset
set_top switch_top
add_files ./src/hash_engine.cpp -cflags "-I. -I./include"
add_files ./src/rx_engine.cpp -cflags "-I. -I./include"
add_files ./src/scheduler_nb1p_iSLIP.cpp -cflags "-I. -I./include"
add_files ./src/scheduler_nb1p_RoundRobin.cpp -cflags "-I. -I./include"
add_files ./src/scheduler_nb1p_EDRRM.cpp -cflags "-I. -I./include"
add_files ./src/scheduler_1b1p_iSLIP.cpp -cflags "-I. -I./include"
add_files ./src/scheduler_1b1p_RoundRobin.cpp -cflags "-I. -I./include"
add_files ./src/switch_top.cpp -cflags "-I. -I./include"
add_files -tb ./tests/integrated_tb.cpp -cflags "-I. -I./include"
open_solution "solution1" -flow_target vitis
set_part {xcu26-vsva1365-2LV-e}
create_clock -period 10 -name default
csim_design
csynth_design
exit

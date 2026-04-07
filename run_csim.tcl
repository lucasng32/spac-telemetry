open_project Experiment
set_top switch_top
add_files ./src/hash_engine.cpp -cflags "-I. -I./include"
add_files ./src/rx_engine.cpp -cflags "-I. -I./include"
add_files ./src/scheduler_nb1p_iSLIP.cpp -cflags "-I. -I./include"
add_files ./src/switch_top.cpp -cflags "-I. -I./include"
add_files -tb ./tests/simple_tb.cpp -cflags "-I. -I./include"
open_solution "solution"
set_part {xcu26-vsva1365-2LV-e}
create_clock -period 10 -name default
csim_design
exit

open_project hll_prj -reset
set_top hll_top_opt
add_files ./hll/hll_top.cpp -cflags "-I. -I./hll"
add_files -tb ./hll/hll_tb.cpp -cflags "-I. -I./hll"
open_solution sol -flow_target vitis
set_part {xcu26-vsva1365-2LV-e}
create_clock -period 10 -name default
config_compile -name_max_length 256
config_interface -m_axi_addr64
csim_design
csynth_design
cosim_design -rtl verilog -tool auto -trace_level all
exit

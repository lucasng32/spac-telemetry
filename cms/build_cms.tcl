open_project cms_prj -reset

set_top cms_top_opt

# Source paths
add_files ./cms/cms_top.cpp -cflags "-I. -I./cms"
add_files -tb ./cms/cms_tb.cpp -cflags "-I. -I./cms"

open_solution "solution1" -flow_target vitis

set_part {xcu26-vsva1365-2LV-e}

create_clock -period 10 -name default

config_compile -name_max_length 256
config_interface -m_axi_addr64

# C Simulation
csim_design

# Synthesis
csynth_design

# Co-simulation
cosim_design -rtl verilog -tool auto -trace_level all

exit

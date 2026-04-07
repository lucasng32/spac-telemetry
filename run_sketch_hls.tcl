open_project sketch_prj -reset

set_top sketch_top

set CFLAGS_SYNTH "-I. -I./include -I./sketch"

add_files ./sketch/telemetry_top.cpp -cflags $CFLAGS_SYNTH
add_files -tb ./sketch/hll_basic_tb.cpp -cflags $CFLAGS_SYNTH

open_solution "solution1" -flow_target vitis

set_part {xcu26-vsva1365-2LV-e}

create_clock -period 10 -name default

config_compile -name_max_length 256
config_interface -m_axi_addr64

csynth_design
cosim_design -rtl verilog -tool auto -trace_level all
exit

open_project sketch_prj

set_top sketch_top

set CFLAGS_SYNTH "-I. -I./include"

add_files ./sketch/cms.hpp -cflags $CFLAGS_SYNTH
add_files ./sketch/sketch_top.cpp -cflags $CFLAGS_SYNTH
add_files ./include/common.hpp -cflags $CFLAGS_SYNTH
add_files packet.hpp -cflags $CFLAGS_SYNTH

# add_files -tb ./sketch/sketch_basic_tb.cpp -cflags $CFLAGS_SYNTH
add_files -tb ./sketch/sketch_trace_tb.cpp -cflags $CFLAGS_SYNTH

open_solution "solution1" -flow_target vitis

set_part {xcu26-vsva1365-2LV-e}

create_clock -period 10 -name default
# csynth_design
cosim_design -rtl verilog -tool auto -trace_level all
exit
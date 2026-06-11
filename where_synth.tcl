open_project where_synth_prj -reset
add_files where_synth.cpp -cflags "-I. -I./cms"
foreach {sol top} {sol_nofilter cms_nofilter_top sol_filter cms_filter_top} {
    open_solution $sol -flow_target vitis
    set_part {xcu26-vsva1365-2LV-e}
    create_clock -period 10 -name default
    config_compile -name_max_length 256
    set_top $top
    csynth_design
    close_solution
}
exit

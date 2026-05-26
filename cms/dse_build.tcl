set project_name "cms_dse"
open_project $project_name -reset
set_top cms_top_opt

set cflags "-I. -I./cms -DCFG_DEPTH=${::env(CMS_D)} -DCFG_WIDTH=${::env(CMS_W)} -DCFG_ACC=${::env(CMS_ACC)} -DCFG_BYPASS=${::env(CMS_BYPASS)} -DCFG_KEY_BITS=${::env(CMS_KEY_BITS)} -DCFG_VAL_BITS=${::env(CMS_VAL_BITS)}"

add_files ./cms/cms_top.cpp -cflags $cflags

open_solution "sol" -flow_target vitis
set_part {xcu26-vsva1365-2LV-e}
create_clock -period 10 -name default
config_compile -name_max_length 256
config_interface -m_axi_addr64

csynth_design
exit

idf_component_register(SRCS "app_main.c" "shockburst/sb_tables.c" "shockburst/sb_phy.c"
                       INCLUDE_DIRS "." "shockburst"
                       REQUIRES esp_sdr sdr_os esp_timer heap freertos)

set_source_files_properties(shockburst/sb_tables.c shockburst/sb_phy.c
                            PROPERTIES COMPILE_OPTIONS "-O2;-Wall;-Wextra;-Werror")
set_source_files_properties(shockburst/sb_phy.c
                            PROPERTIES COMPILE_DEFINITIONS "SB_RX_ONLY=1")

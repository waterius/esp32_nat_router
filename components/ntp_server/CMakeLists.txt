idf_component_register(
    SRCS "ntp_server.c" "ntp_state.c" "cmd_ntp.c"
    INCLUDE_DIRS "include" "."
    REQUIRES lwip esp_timer log freertos console
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Os)

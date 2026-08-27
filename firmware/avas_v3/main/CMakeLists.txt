idf_component_register(
    SRCS
        "main.c"
        "can_reader.c"
        "avas_logic.c"
        "aw_writer_rs485.c"
    INCLUDE_DIRS "."
    REQUIRES
        driver
        esp_timer
        nvs_flash
)

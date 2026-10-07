 idf_component_register(SRCS "app_main.c" "event_engine.c" "config.c" "record_store.c" "network.c" "cloud.c" "clock_service.c" "status_led.c"
 INCLUDE_DIRS "." EMBED_TXTFILES "setup.html" REQUIRES driver esp_wifi esp_netif esp_event esp_http_server esp_http_client esp_timer esp_partition nvs_flash json mbedtls app_update)

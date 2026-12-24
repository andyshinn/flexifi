# ESP-IDF component. The Arduino library in src/ is not part of this build.
idf_component_register(SRCS "idf/src/flexifi.cpp"
                       INCLUDE_DIRS "idf/include"
                       REQUIRES esp_http_server
                       PRIV_REQUIRES esp_wifi esp_netif esp_event nvs_flash)

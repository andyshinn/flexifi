# The component manager adds flexifi, from idf_component.yml.
idf_component_register(SRCS "main.cpp"
                       PRIV_REQUIRES esp_event esp_http_server esp_netif nvs_flash
                       EMBED_FILES "page.html")

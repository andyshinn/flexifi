# ESP-IDF component. The Arduino library in arduino/ is not part of this build; common/ and web/ are in both.

# Kconfig values are not known in ESP-IDF's first pass, which only collects REQUIRES. The files to
# embed count in the second pass, where they are.
set(pages)
if(CONFIG_FLEXIFI_BUILTIN_PAGES)
    set(pages "web/templates/modern.html"
              "web/templates/classic.html"
              "web/templates/minimal.html"
              "web/css/modern.css"
              "web/css/classic.css"
              "web/css/minimal.css"
              "web/js/portal.js")
endif()

idf_component_register(SRCS "common/flexifi/html.cpp"
                            "common/flexifi/parameter.cpp"
                            "common/flexifi/password.cpp"
                            "idf/src/core.cpp"
                            "idf/src/dns_responder.cpp"
                            "idf/src/flexifi.cpp"
                            "idf/src/network_store.cpp"
                            "idf/src/parameter_store.cpp"
                            "idf/src/portal_http.cpp"
                            "idf/src/text.cpp"
                       INCLUDE_DIRS "idf/include" "common"
                       REQUIRES esp_http_server
                       PRIV_REQUIRES esp_wifi esp_netif esp_event esp_timer nvs_flash lwip
                       EMBED_FILES ${pages})

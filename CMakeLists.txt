# ESP-IDF component. The Arduino library in src/ is not part of this build; only its pages are shared.
idf_component_register(SRCS "idf/src/core.cpp"
                            "idf/src/dns_responder.cpp"
                            "idf/src/flexifi.cpp"
                            "idf/src/network_store.cpp"
                            "idf/src/portal_http.cpp"
                            "idf/src/text.cpp"
                       INCLUDE_DIRS "idf/include"
                       REQUIRES esp_http_server
                       PRIV_REQUIRES esp_wifi esp_netif esp_event esp_timer nvs_flash lwip
                       EMBED_FILES "src/web/templates/modern.html"
                                   "src/web/templates/classic.html"
                                   "src/web/templates/minimal.html"
                                   "src/web/css/modern.css"
                                   "src/web/css/classic.css"
                                   "src/web/css/minimal.css"
                                   "src/web/js/portal.js")

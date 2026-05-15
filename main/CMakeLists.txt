idf_component_register(
    SRCS "main.cpp" "display.cpp" "wifi_manager.cpp" "web_server.cpp" "matter_handler.cpp"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "index.html"
    REQUIRES esp_wifi esp_netif esp_event nvs_flash mdns esp_http_server
             esp_matter esp_matter_console chip
)

# Enable C++23 for this component (overrides the build-wide gnu++17 from esp-matter)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_23)
# esp_matter.h / CHIP headers require this define
target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")

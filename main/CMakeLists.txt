idf_component_register(
    SRCS "main.cpp" "display.cpp" "wifi_manager.cpp" "web_server.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_netif esp_event nvs_flash mdns esp_http_server
)

# Enable C++23 for this component
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_23)

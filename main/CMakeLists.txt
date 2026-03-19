idf_component_register(
    SRCS "main.cpp" "display.cpp"
    INCLUDE_DIRS "."
)

# Enable C++23 for this component
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_23)

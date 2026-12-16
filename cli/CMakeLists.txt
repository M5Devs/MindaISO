add_executable(mindaiso-cli
    main.cpp
)

target_link_libraries(mindaiso-cli PRIVATE mindaiso::mindaiso)

target_compile_features(mindaiso-cli PRIVATE cxx_std_20)

mindaiso_apply_common_flags(mindaiso-cli)

install(TARGETS mindaiso-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

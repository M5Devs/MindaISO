add_executable(mindaiso
    main.cpp
)

target_link_libraries(mindaiso PRIVATE mindaiso::mindaiso)

target_compile_features(mindaiso PRIVATE cxx_std_20)

mindaiso_apply_common_flags(mindaiso)

install(TARGETS mindaiso RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

set(CMAKE_FOLDER Lib)

# Emulate (the core: scheduler, memory maps, components, CPUs) and AudioSync
# (the FIFO, resampler and rate control over MakeASound's core), SettingsStore
# (settings kept between runs, over eacp-core and Miro), then Drivers (the
# boards, over Emulate). Each library is one folder here with its own
# CMakeLists.txt.
foreach (library Emulate AudioSync SettingsStore Drivers)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${library}/CMakeLists.txt")
        add_subdirectory(${library})
    endif ()
endforeach ()

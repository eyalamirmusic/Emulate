set(CMAKE_FOLDER Lib/AudioSync)

# AudioSync: a sample stream between two clocks (FIFO, resampler, rate control,
# filters) over MakeASound's core alone, with nothing emulation-specific, so it
# can move into MakeASound as is. Included as <AudioSync/...>.
add_library(AudioSync STATIC
        SampleFifo.cpp
        Resampler.cpp
        RateController.cpp
        Filters.cpp
        SyncedStream.cpp)

target_link_libraries(AudioSync PUBLIC MakeASoundCore)
target_include_directories(AudioSync PUBLIC ${CMAKE_CURRENT_LIST_DIR}/..)
target_compile_features(AudioSync PUBLIC cxx_std_20)

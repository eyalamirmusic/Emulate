set(CMAKE_FOLDER Lib/SettingsStore)

# SettingsStore: a reflected struct kept between runs as a versioned JSON file
# in the app's per-user folder, over eacp-core and Miro alone, with nothing
# emulation-specific, so it can move into eacp as is. Included as
# <SettingsStore/...>.
add_library(SettingsStore STATIC
        Store.cpp
        Store.h)

target_link_libraries(SettingsStore PUBLIC eacp-core Miro)
target_include_directories(SettingsStore PUBLIC ${CMAKE_CURRENT_LIST_DIR}/..)
target_compile_features(SettingsStore PUBLIC cxx_std_20)

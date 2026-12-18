# SettingsStoreTests: SettingsStore linked on its own (eacp-core and Miro under
# it), the way it would be tested in eacp.
nano_add_executable(SettingsStoreTests
        SOURCES StoreTests.cpp
        TARGETS SettingsStore)

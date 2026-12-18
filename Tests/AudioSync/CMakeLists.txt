# AudioSyncTests: AudioSync linked on its own (with MakeASound's core under it),
# the way MakeASoundCoreTests proves the core needs no device backend.
nano_add_executable(AudioSyncTests
        SOURCES SampleFifoTests.cpp ResamplerTests.cpp RateControllerTests.cpp
        FilterTests.cpp SyncedStreamTests.cpp
        TARGETS AudioSync)

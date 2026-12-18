include(CPM)

# Fetched after eacp (see the root CMakeLists.txt), which brings Miro and
# ea_data_structures along. CPM keys on the package name, so MakeASound finds all
# three already populated and reuses them.
#
# Emulate needs the core (MakeASoundCore, which AudioSync builds on) and the
# device library (audio output), and nothing else: no plugin core, hosting,
# validator, MSampler, apps, examples or tests, and no MIDI.
#
# -DCPM_MakeASound_SOURCE=<path> uses a local checkout.
CPMAddPackage(
        NAME MakeASound
        GITHUB_REPOSITORY eyalamirmusic/MakeASound
        GIT_TAG develop
        EXCLUDE_FROM_ALL YES
        OPTIONS
        "MAKEASOUND_BUILD_ALL OFF"
        "MAKEASOUND_BUILD_APPS OFF"
        "MAKEASOUND_BUILD_TESTS OFF"
        "MAKEASOUND_BUILD_EXAMPLES OFF"
        "MAKEASOUND_BUILD_PLUGIN OFF"
        "MAKEASOUND_BUILD_HOSTING OFF"
        "MAKEASOUND_BUILD_VALIDATOR OFF"
        "MAKEASOUND_BUILD_STRESSOR OFF"
        "MAKEASOUND_BUILD_AAX OFF"
        "MAKEASOUND_BUILD_CLAP OFF"
        "MAKEASOUND_INSTALL_PLUGINS OFF"
        "MAKEASOUND_BUILD_DEVICES ON"
        "MAKEASOUND_BUILD_MSAMPLER OFF"
        "MAKEASOUND_BUILD_OGG_VORBIS OFF"
        "MAKEASOUND_MIDI_BACKEND Null")

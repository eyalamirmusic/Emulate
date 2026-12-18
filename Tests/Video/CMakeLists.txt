# VideoTests: the tile and sprite building blocks on synthetic graphics: ROM
# decoding, resistor-DAC palettes, tilemaps, sprites, rotation, and a pinned
# hash of a whole composed scene, with a timing benchmark printed.
nano_add_executable(VideoTests
        SOURCES GfxDecoderTests.cpp PaletteTests.cpp TilemapTests.cpp
        SpriteTests.cpp RotationTests.cpp SceneTests.cpp
        TARGETS Emulate)

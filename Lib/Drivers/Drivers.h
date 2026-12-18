#pragma once

// The boards, and what they share: ROM loading from a folder or zip, WAV
// samples and sample playback, and the driver registry that lists them.

#include "Common/Crc32.h"
#include "Common/RomLoader.h"
#include "Common/RomSource.h"
#include "Common/SamplePlayer.h"
#include "Common/Samples.h"
#include "Midway8080BW/Midway8080BW.h"
#include "Midway8080BW/Midway8080BWDrivers.h"
#include "NamcoZ80Maze/NamcoZ80Maze.h"
#include "NamcoZ80Maze/NamcoZ80MazeDrivers.h"
#include "Registry/BuiltInDrivers.h"
#include "Technos68k/Technos68k.h"
#include "Technos68k/Technos68kDrivers.h"
#include "Registry/DriverRegistry.h"
#include "Registry/GameLists.h"

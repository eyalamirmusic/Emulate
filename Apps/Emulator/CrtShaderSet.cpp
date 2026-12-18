#include "CrtShader.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

// Every shader the Emulator draws with of its own, for
// eacp_add_precompiled_shaders to compile at build time. Built into the
// Emulator-shaders tool, not the app.
EACP_SHADER_SET()
{
    visit<Emulate::CrtShader>();
}

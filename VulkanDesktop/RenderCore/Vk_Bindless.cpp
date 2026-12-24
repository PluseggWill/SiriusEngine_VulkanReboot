// Windows-only env overrides: FORCE_MATERIAL_BATCH, BINDLESS_RENDERDOC_OK.
#include "Vk_Bindless.h"

#include "../Util/Util_Logger.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <cstdlib>

namespace {

bool EnvTruthy( const char* aName ) {
#ifdef _MSC_VER
    char*  value = nullptr;
    size_t len   = 0;
    if ( _dupenv_s( &value, &len, aName ) != 0 || value == nullptr ) {
        return false;
    }
    const bool truthy = value[ 0 ] != '\0' && value[ 0 ] != '0';
    free( value );
    return truthy;
#else
    const char* value = std::getenv( aName );
    return value != nullptr && value[ 0 ] != '\0' && value[ 0 ] != '0';
#endif
}

}  // namespace

Vk_RenderMaterialPath Vk_SelectRenderMaterialPath( const Vk_BindlessCapabilities& aCaps ) {
    if ( EnvTruthy( "FORCE_MATERIAL_BATCH" ) ) {
        UtilLogger::Info( "BINDLESS", "FORCE_MATERIAL_BATCH set - using Batch material path." );
        return Vk_RenderMaterialPath::Batch;
    }

    if ( GetModuleHandleA( "renderdoc.dll" ) != nullptr && !EnvTruthy( "BINDLESS_RENDERDOC_OK" ) ) {
        UtilLogger::Info( "BINDLESS", "RenderDoc detected - using Batch (set BINDLESS_RENDERDOC_OK=1 to keep bindless)." );
        return Vk_RenderMaterialPath::Batch;
    }

    if ( aCaps.myDescriptorIndexingExtension && aCaps.myRuntimeDescriptorArray && aCaps.myNonUniformIndexing ) {
        return Vk_RenderMaterialPath::Bindless;
    }
    return Vk_RenderMaterialPath::Batch;
}

const char* Vk_RenderMaterialPathName( Vk_RenderMaterialPath aPath ) {
    return aPath == Vk_RenderMaterialPath::Bindless ? "Bindless" : "Batch";
}

#include "Util_PerfLog.h"

#include "Util_EngineConfig.h"
#include "Util_ResolvePath.h"

#include <fstream>
#include <mutex>
#include <stdexcept>

namespace {

std::mutex    gPerfLogMutex;
std::ofstream gPerfLogStream;
bool          gPerfLogOpened = false;

void EnsurePerfLogOpen( const Util_EngineConfig& aConfig ) {
    if ( gPerfLogOpened ) {
        return;
    }
    const std::string logical = aConfig.GetPerfLogPath();
    if ( logical.empty() ) {
        return;
    }
    const std::string resolved = UtilResolvePath::Resolve( aConfig, logical );
    gPerfLogStream.open( resolved, std::ios::out | std::ios::trunc );
    if ( !gPerfLogStream.is_open() ) {
        throw std::runtime_error( "UtilPerfLog: cannot open " + resolved );
    }
    gPerfLogOpened = true;
}

}  // namespace

namespace UtilPerfLog {

void AppendFrame( const Util_EngineConfig& aConfig, uint64_t aFrameIndex, float aFrameMs, uint32_t aDrawCalls, uint32_t aVisibleDraws, uint32_t aActiveViews,
                  const char* aMaterialPath, float aWorkMs, float aPresentWaitMs, float aFenceWaitMs, uint32_t aShadowDrawCalls, float aShadowRecordMs ) {
    if ( aConfig.GetPerfLogPath().empty() ) {
        return;
    }

    std::lock_guard< std::mutex > lock( gPerfLogMutex );
    EnsurePerfLogOpen( aConfig );

    const char* pathName = ( aMaterialPath != nullptr && aMaterialPath[ 0 ] != '\0' ) ? aMaterialPath : "Unknown";
    gPerfLogStream << "{\"schemaVersion\":2,\"frameIndex\":" << aFrameIndex << ",\"frameMs\":" << aFrameMs << ",\"drawCalls\":" << aDrawCalls
                   << ",\"visibleDraws\":" << aVisibleDraws << ",\"activeViews\":" << aActiveViews << ",\"materialPath\":\"" << pathName << "\",\"workMs\":" << aWorkMs
                   << ",\"presentWaitMs\":" << aPresentWaitMs << ",\"gpuFenceWaitMs\":" << aFenceWaitMs << ",\"shadowDrawCalls\":" << aShadowDrawCalls
                   << ",\"shadowRecordMs\":" << aShadowRecordMs << "}\n";
    // Buffer samples to avoid synchronous disk flushes distorting each measured frame.
}

}  // namespace UtilPerfLog

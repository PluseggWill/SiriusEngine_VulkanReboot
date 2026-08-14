#include "Gfx_ObjectiveRuntime.h"

#include "../../Util/Util_Logger.h"

namespace {

float HorizontalDistance( const glm::vec3& aFrom, const glm::vec3& aTo ) {
    const glm::vec2 delta = glm::vec2( aFrom.x - aTo.x, aFrom.y - aTo.y );
    return glm::length( delta );
}

void LogOutcomeOnce( Gfx_ObjectiveRuntimeState& aState, const char* aMessage ) {
    if ( aState.myLoggedOutcome ) {
        return;
    }
    UtilLogger::Info( "SLICE", aMessage );
    aState.myLoggedOutcome = true;
}

}  // namespace

void Gfx_ResetObjectiveRuntime( Gfx_ObjectiveRuntimeState& aState ) {
    aState.myOutcome        = Gfx_ObjectiveOutcome::Playing;
    aState.myElapsedSeconds = 0.0f;
    aState.myLoggedOutcome  = false;
}

void Gfx_TickObjectiveRuntime( const Gfx_SceneObjectiveDesc& aObjective, const glm::vec3& aCameraPosition, float aDeltaSeconds, Gfx_ObjectiveRuntimeState& aState ) {
    if ( aObjective.myType == Gfx_SceneObjectiveType::None || aState.myOutcome != Gfx_ObjectiveOutcome::Playing ) {
        return;
    }

    aState.myElapsedSeconds += aDeltaSeconds;

    switch ( aObjective.myType ) {
    case Gfx_SceneObjectiveType::Reach:
        if ( HorizontalDistance( aCameraPosition, aObjective.myTargetPosition ) <= aObjective.myRadius ) {
            aState.myOutcome = Gfx_ObjectiveOutcome::Won;
            LogOutcomeOnce( aState, "Objective won: reached target" );
            return;
        }
        if ( aObjective.myTimeLimitSeconds > 0.0f && aState.myElapsedSeconds >= aObjective.myTimeLimitSeconds ) {
            aState.myOutcome = Gfx_ObjectiveOutcome::Lost;
            LogOutcomeOnce( aState, "Objective lost: time limit" );
        }
        break;
    default:
        break;
    }
}

#include "Util_ObjectivePanel.h"

#include <imgui.h>

namespace UtilObjectivePanel {

void DrawHud( const Gfx_SceneObjectiveDesc& aObjective, const Gfx_ObjectiveRuntimeState& aState, bool aShowHud ) {
    if ( aObjective.myType == Gfx_SceneObjectiveType::None || !aShowHud ) {
        return;
    }

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos( ImVec2( display.x * 0.5f, 10.f ), ImGuiCond_FirstUseEver, ImVec2( 0.5f, 0.f ) );
    ImGui::SetNextWindowBgAlpha( 0.85f );
    ImGui::Begin( "Objective", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav );

    switch ( aObjective.myType ) {
    case Gfx_SceneObjectiveType::Reach: {
        ImGui::TextUnformatted( "Reach the target" );
        const float remaining = aObjective.myTimeLimitSeconds - aState.myElapsedSeconds;
        if ( aState.myOutcome == Gfx_ObjectiveOutcome::Playing ) {
            ImGui::Text( "Time left: %.0fs", remaining > 0.0f ? remaining : 0.0f );
        }
        else if ( aState.myOutcome == Gfx_ObjectiveOutcome::Won ) {
            ImGui::TextColored( ImVec4( 0.3f, 1.f, 0.4f, 1.f ), "Complete!" );
        }
        else {
            ImGui::TextColored( ImVec4( 1.f, 0.35f, 0.3f, 1.f ), "Failed — press R to restart" );
        }
        break;
    }
    default:
        break;
    }

    ImGui::TextDisabled( "R = restart scene" );
    ImGui::End();
}

}  // namespace UtilObjectivePanel

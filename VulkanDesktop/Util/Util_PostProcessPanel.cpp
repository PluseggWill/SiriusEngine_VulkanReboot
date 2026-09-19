#include "Util_PostProcessPanel.h"

#include <imgui.h>

namespace UtilPostProcessPanel {

void BuildContents( bool aHybridDeferred, Gfx_PostSettings& aPostSettings, Actions& aOutActions ) {
    aOutActions = {};

    if ( !aHybridDeferred ) {
        ImGui::TextDisabled( "Post-process (tonemap / bloom) requires render preset HybridDeferred." );
        return;
    }

    ImGui::TextDisabled( "HDR scene color -> optional TAA -> optional bloom -> tonemap to swapchain." );

    ImGui::Separator();
    ImGui::Text( "Temporal AA (W2)" );
    const bool taaWasEnabled = aPostSettings.myTaaEnabled;
    if ( ImGui::Checkbox( "TAA enabled", &aPostSettings.myTaaEnabled ) ) {
        if ( aPostSettings.myTaaEnabled && !taaWasEnabled ) {
            aOutActions.myClearTaaHistoryReady       = true;
            aOutActions.myRequestTemporalManualReset = true;
        }
        else if ( !aPostSettings.myTaaEnabled && taaWasEnabled ) {
            aOutActions.myClearTaaHistoryReady = true;
        }
    }
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Halton + Catmull-Rom + YCoCg clip; unjittered MV classify for static rest; Karis current; MV dilation." );
    }
    ImGui::SliderFloat( "TAA history blend", &aPostSettings.myTaaBlend, 0.0f, 0.98f );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Base history weight. At rest the shader further lowers current weight. Lower = sharper / more flicker." );
    }
    ImGui::SliderFloat( "TAA variance gamma", &aPostSettings.myTaaVarianceGamma, 0.5f, 2.5f );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "YCoCg clip AABB = mu +/- gamma*sigma. Widens ~2.5x when unjittered motion is below deadzone." );
    }
    ImGui::SliderFloat( "TAA sharpen", &aPostSettings.myTaaSharpen, 0.0f, 1.5f );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Unsharp after resolve; fully off when camera is static (avoids Halton shimmer)." );
    }

    ImGui::Separator();
    ImGui::Text( "Tonemap" );
    ImGui::Checkbox( "Tonemap enabled", &aPostSettings.myTonemapEnabled );
    ImGui::SliderFloat( "Exposure", &aPostSettings.myExposure, 0.1f, 4.f );
    const char* tonemapModes[] = { "Reinhard", "ACES" };
    int         tonemapMode    = aPostSettings.myTonemapMode;
    if ( ImGui::Combo( "Tonemap mode", &tonemapMode, tonemapModes, 2 ) ) {
        aPostSettings.myTonemapMode = tonemapMode;
    }

    ImGui::Separator();
    ImGui::Text( "Bloom" );
    ImGui::Checkbox( "Bloom enabled", &aPostSettings.myBloomEnabled );
    ImGui::SliderFloat( "Bloom threshold", &aPostSettings.myBloomThreshold, 0.5f, 4.f );
    ImGui::SliderFloat( "Bloom soft knee", &aPostSettings.myBloomSoftKnee, 0.f, 1.f );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Smooth highlight extraction around the scene-linear threshold; zero uses a hard knee." );
    }
    ImGui::SliderFloat( "Bloom intensity", &aPostSettings.myBloomIntensity, 0.f, 2.f );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Adds blurred HDR highlights after threshold; modulated in tonemap pass." );
    }
}

}  // namespace UtilPostProcessPanel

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
    ImGui::Text( "Temporal AA (v0.6)" );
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
        ImGui::SetTooltip( "Halton jitter + Catmull-Rom history + YCoCg variance clip." );
    }
    ImGui::SliderFloat( "TAA history blend", &aPostSettings.myTaaBlend, 0.0f, 0.98f );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Base history weight (velocity increases current-frame weight). Lower = sharper." );
    }
    ImGui::SliderFloat( "TAA variance gamma", &aPostSettings.myTaaVarianceGamma, 0.5f, 2.5f );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "YCoCg variance clip AABB = mu +/- gamma*sigma. Lower = less ghosting, more flicker." );
    }
    const char* taaDebugModes[] = {
        "Resolved", "Raw MV", "Jitter Delta", "Real Motion", "Depth Reject", "History Weight", "Clip Amount", "MV/Jitter Split", "Real Motion x16"
    };
    int taaDebugMode = aPostSettings.myTaaDebugMode;
    if ( ImGui::Combo( "TAA debug view", &taaDebugMode, taaDebugModes, 9 ) ) {
        aPostSettings.myTaaDebugMode = taaDebugMode;
    }
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Debug view is displayed after TAA without writing into TAA history." );
    }
    ImGui::SliderInt( "TAA debug hold frames", &aPostSettings.myTaaDebugHoldFrames, 1, 64 );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Refreshes the debug texture once per N frames; normal TAA/history still updates every frame." );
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
    ImGui::SliderFloat( "Bloom intensity", &aPostSettings.myBloomIntensity, 0.f, 2.f );
    if ( ImGui::IsItemHovered() ) {
        ImGui::SetTooltip( "Adds blurred HDR highlights after threshold; modulated in tonemap pass." );
    }
}

}  // namespace UtilPostProcessPanel

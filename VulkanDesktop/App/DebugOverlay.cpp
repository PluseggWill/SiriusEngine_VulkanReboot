// Pre-record ImGui panels (phase 2 peel). All debug UI orchestration lives here (App thread).
#include "DebugOverlay.h"

#include "../Gfx/Gfx_RenderCamera.h"
#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Gfx/PostEffect/Gfx_PostSettings.h"
#include "../Gfx/Scene/Gfx_SceneDesc.h"
#include "../RenderCore/Vk_FrameCpuPrepResult.h"
#include "../RenderCore/Vk_Renderer.h"
#include "../RenderCore/Vk_ShadowAoSoftPass.h"
#include "../RenderCore/Vk_Temporal.h"
#include "../RenderCore/Vk_TemporalState.h"
#include "../RenderCore/Vk_Types.h"
#include "../Util/Util_CameraPanel.h"
#include "../Util/Util_FrameStats.h"
#include "../Util/Util_LightingPanel.h"
#include "../Util/Util_ObjectivePanel.h"
#include "../Util/Util_PostProcessPanel.h"
#include "../Util/Util_RenderDebugPanel.h"
#include "../Util/Util_ScenePanel.h"
#include "../Util/Util_StatsOverlay.h"
#include "../Util/Util_TemporalPanel.h"
#include "../Util/Util_TuningPanel.h"
#include "DebugUIState.h"
#include "WorldState.h"
#include <imgui.h>

namespace {

void BuildDebugMenuBar( DebugUIState& aDebugUI ) {
    if ( !ImGui::BeginMainMenuBar() ) {
        return;
    }

    if ( ImGui::BeginMenu( "View" ) ) {
        ImGui::MenuItem( "Performance", nullptr, &aDebugUI.myPanelVisibility.myShowPerformance );
        ImGui::MenuItem( "Engine Debug", nullptr, &aDebugUI.myPanelVisibility.myShowEngineDebug );
        ImGui::MenuItem( "Objective HUD", nullptr, &aDebugUI.myPanelVisibility.myShowObjectiveHud );
        ImGui::EndMenu();
    }

    ImGui::EndMainMenuBar();
}

void BuildPerformanceWindow( DebugUIState& aDebugUI, const Util_FrameStats& aStats ) {
    if ( !aDebugUI.myPanelVisibility.myShowPerformance ) {
        return;
    }

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos( ImVec2( display.x - 10.f, 10.f ), ImGuiCond_FirstUseEver, ImVec2( 1.f, 0.f ) );
    ImGui::SetNextWindowBgAlpha( 0.85f );
    if ( ImGui::Begin( "Performance", &aDebugUI.myPanelVisibility.myShowPerformance ) ) {
        UtilStatsOverlay::BuildContents( aStats );
    }
    ImGui::End();
}

void BuildMultiViewContents( DebugUIState& aDebugUI, const WorldState& aWorld, const Vk_FrameCpuPrepResult& aPrep ) {
    ImGui::Checkbox( "Enable PiP", &aDebugUI.myMultiView.myEnablePiP );
    const bool hasSceneCameras = !aWorld.myLoadedScene.myCameras.empty();
    if ( !hasSceneCameras ) {
        ImGui::TextUnformatted( "No scene cameras in scene JSON." );
    }
    else {
        if ( aDebugUI.myMultiView.mySecondaryCameraIndex >= aWorld.myLoadedScene.myCameras.size() ) {
            aDebugUI.myMultiView.mySecondaryCameraIndex = 0;
        }
        const Gfx_SceneCameraEntry& selected = aWorld.myLoadedScene.myCameras[ aDebugUI.myMultiView.mySecondaryCameraIndex ];
        if ( ImGui::BeginCombo( "Secondary camera", selected.myId.c_str() ) ) {
            for ( uint32_t i = 0; i < static_cast< uint32_t >( aWorld.myLoadedScene.myCameras.size() ); ++i ) {
                const bool isSelected = i == aDebugUI.myMultiView.mySecondaryCameraIndex;
                if ( ImGui::Selectable( aWorld.myLoadedScene.myCameras[ i ].myId.c_str(), isSelected ) ) {
                    aDebugUI.myMultiView.mySecondaryCameraIndex = i;
                }
                if ( isSelected ) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
    }
    ImGui::Text( "Active views: %u", aPrep.myActiveViewCount );
}

void BuildEngineDebugWindow( const Util_EngineConfig& aConfig, DebugUIState& aDebugUI, const WorldState& aWorld, Vk_Renderer& aCore, const Gfx_RenderCamera& aFlyCamera,
                             const Vk_FrameCpuPrepResult& aPrep ) {
    if ( !aDebugUI.myPanelVisibility.myShowEngineDebug ) {
        return;
    }

    Gpu_EnvironmentData&  anEnvironment     = aCore.GetEnvironmentData();
    Gfx_LightingSettings& aLightingSettings = aCore.GetLightingSettings();
    Gfx_AoSettings&       aAoSettings       = aCore.GetAoSettings();
    Gfx_PostSettings&     aPostSettings     = aCore.GetPostSettings();

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos( ImVec2( 10.f, display.y - 10.f ), ImGuiCond_FirstUseEver, ImVec2( 0.f, 1.f ) );
    ImGui::SetNextWindowSize( ImVec2( 440.f, 380.f ), ImGuiCond_FirstUseEver );
    ImGui::SetNextWindowBgAlpha( 0.9f );
    if ( ImGui::Begin( "Engine Debug", &aDebugUI.myPanelVisibility.myShowEngineDebug ) ) {
        UtilTuningPanel::BuildToolbar( aConfig, anEnvironment, aLightingSettings, aAoSettings, aPostSettings, aDebugUI );
        ImGui::Separator();
        if ( ImGui::BeginTabBar( "EngineDebugTabs", ImGuiTabBarFlags_None ) ) {
            if ( ImGui::BeginTabItem( "Scene" ) ) {
                UtilScenePanel::BuildContents( aConfig, aDebugUI.myScenePanel );
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "Render" ) ) {
                UtilRenderDebugPanel::BuildContents( aConfig, aDebugUI.myRenderDebug, anEnvironment, aPrep.myTotalOpaqueDraws, aPrep.myTotalTransparentDraws );
                aAoSettings.myHiZDebugMip = aDebugUI.myRenderDebug.myHiZDebugMip;
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "Lighting" ) ) {
                UtilLightingPanel::BuildSunContents( anEnvironment, aDebugUI.myViewportOverlays.mySunGizmo );
                ImGui::Separator();
                UtilLightingPanel::BuildShadowIblContents( aLightingSettings );
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "Shadow" ) ) {
                UtilLightingPanel::BuildShadowContents( aLightingSettings );
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "DDGI" ) ) {
                UtilLightingPanel::BuildDdgiContents( aLightingSettings, aFlyCamera, aDebugUI.myViewportOverlays.myDdgiVolumeBounds );
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "AO" ) ) {
                UtilLightingPanel::BuildAoContents( aAoSettings );
                ImGui::Separator();
                const float oldContactSoftScale = aAoSettings.myContactSoftScale;
                UtilLightingPanel::BuildContactSoftContents( aAoSettings );
                if ( oldContactSoftScale != aAoSettings.myContactSoftScale ) {
                    Vk_ShadowAoSoftPass::RecreateForExtent( aCore );
                }
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "Post" ) ) {
                UtilPostProcessPanel::Actions postActions{};
                UtilPostProcessPanel::BuildContents( aCore.RenderFeatures().myHybridDeferred, aPostSettings, postActions );
                if ( postActions.myClearTaaHistoryReady ) {
                    aCore.myPasses.myPostProcessState.myGfx.myTaaHistoryReady = false;
                }
                if ( postActions.myRequestTemporalManualReset ) {
                    Vk_Temporal::RequestReset( aCore, Vk_TemporalResetFlag::Manual );
                }
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "Temporal" ) ) {
                UtilTemporalPanel::State temporalState{};
                temporalState.myJitterEnabled           = aCore.myTemporalState.myJitterEnabled;
                temporalState.myHaltonIndex             = aCore.myTemporalState.myHaltonIndex;
                temporalState.myJitterNdc               = aCore.myTemporalState.myJitterNdc;
                temporalState.myJitterPixel             = aCore.myTemporalState.myJitterPixel;
                temporalState.myHistoryValid            = aCore.myTemporalState.myHistoryValid;
                temporalState.myLastAppliedResetReasons = aCore.myTemporalState.myLastAppliedResetReasons;
                UtilTemporalPanel::Actions temporalActions{};
                UtilTemporalPanel::BuildContents( temporalState, aPostSettings.myTaaEnabled, temporalActions );
                aCore.myTemporalState.myJitterEnabled = temporalState.myJitterEnabled;
                if ( temporalActions.myRequestManualReset ) {
                    Vk_Temporal::RequestReset( aCore, Vk_TemporalResetFlag::Manual );
                }
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "Camera" ) ) {
                UtilCameraPanel::BuildContents( aDebugUI.myCameraSettings, aFlyCamera );
                ImGui::EndTabItem();
            }
            if ( ImGui::BeginTabItem( "Views" ) ) {
                BuildMultiViewContents( aDebugUI, aWorld, aPrep );
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

}  // namespace

void BuildDebugOverlayPanels( const Util_EngineConfig& aConfig, DebugUIState& aDebugUI, const WorldState& aWorld, Vk_Renderer& aCore, const Gfx_RenderCamera& aFlyCamera,
                              const Vk_FrameCpuPrepResult& aPrep ) {
    BuildDebugMenuBar( aDebugUI );
    BuildPerformanceWindow( aDebugUI, aCore.myFrameStats );
    UtilObjectivePanel::DrawHud( aWorld.myLoadedScene.myObjective, aDebugUI.myObjectiveRuntime, aDebugUI.myPanelVisibility.myShowObjectiveHud );
    BuildEngineDebugWindow( aConfig, aDebugUI, aWorld, aCore, aFlyCamera, aPrep );
    UtilLightingPanel::DrawViewportSunGizmo( aCore.GetEnvironmentData(), aCore.GetLightingSettings(), aFlyCamera, aDebugUI.myViewportOverlays.mySunGizmo,
                                             aDebugUI.myViewportOverlays.myDdgiVolumeBounds );
}

#pragma once

#include "../Gfx/Scene/Gfx_ObjectiveRuntime.h"
#include "../Util/Util_InputSnapshot.h"
#include "../Util/Util_RenderDebugPanel.h"
#include "../Util/Util_ScenePanel.h"

// Application-owned ImGui / debug toggles. Per-frame skip/LOD flags copied into Gfx_FrameDebugToggles for RenderCore.
struct DebugUIState {
    struct PanelVisibility {
        bool myShowPerformance  = true;
        bool myShowEngineDebug  = true;
        bool myShowObjectiveHud = true;
    };

    struct MultiViewState {
        bool     myEnablePiP            = false;
        uint32_t mySecondaryCameraIndex = 1;
    };

    // Viewport overlay draw toggles (Lighting / DDGI tabs; persisted via user-tuning.json).
    struct ViewportOverlays {
        bool mySunGizmo         = true;
        bool myDdgiVolumeBounds = true;
    };

    PanelVisibility             myPanelVisibility;
    MultiViewState              myMultiView;
    ViewportOverlays            myViewportOverlays;
    UtilScenePanel::State       myScenePanel;
    UtilRenderDebugPanel::State myRenderDebug;
    Util_CameraSettings         myCameraSettings;
    Gfx_ObjectiveRuntimeState   myObjectiveRuntime;
};

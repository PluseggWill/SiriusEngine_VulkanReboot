#pragma once

// Runtime post-process tuning (ImGui → Renderer session).
struct Gpu_PostSettings {
    float myExposure           = 1.2f;
    bool  myTaaEnabled         = false;
    float myTaaBlend           = 0.875f;  // history weight; lower = sharper / more responsive
    float myTaaVarianceGamma   = 1.25f;   // YCoCg variance clip gamma
    int   myTaaDebugMode       = 0;       // 0 = resolved, >0 = TAA debug view
    int   myTaaDebugHoldFrames = 1;       // debug texture refresh interval; does not affect TAA history
    bool  myTonemapEnabled     = true;
    bool  myBloomEnabled       = false;
    float myBloomThreshold     = 1.0f;
    float myBloomIntensity     = 0.35f;
    int   myTonemapMode        = 1;  // 0 = Reinhard, 1 = ACES
};

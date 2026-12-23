#pragma once

// Runtime post-process tuning (ImGui → Renderer session).
struct Gpu_PostSettings {
    float myExposure           = 1.2f;
    bool  myTaaEnabled         = false;
    float myTaaBlend           = 0.93f;  // history weight; higher = more stable / more ghosting
    float myTaaVarianceGamma   = 1.5f;   // YCoCg variance clip gamma (widens further at rest in shader)
    float myTaaSharpen         = 0.1f;   // post-resolve unsharp; zeroed when static (avoids Halton shimmer)
    int   myTaaDebugMode       = 0;      // 0 = resolved, >0 = TAA debug view
    int   myTaaDebugHoldFrames = 1;      // debug texture refresh interval; does not affect TAA history
    bool  myTonemapEnabled     = true;
    bool  myBloomEnabled       = false;
    float myBloomThreshold     = 1.0f;
    float myBloomSoftKnee      = 0.5f;  // fraction of threshold used for a continuous highlight transition
    float myBloomIntensity     = 0.35f;
    int   myTonemapMode        = 1;  // 0 = Reinhard, 1 = ACES
};

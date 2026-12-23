// GfxTests: CPU-first regression tests for Gfx plus headless RHI contracts.

#include "../Gfx/Culling/Gfx_DrawCullSort.h"
#include "../Gfx/Culling/Gfx_GpuCull.h"
#include "../Gfx/Culling/Gfx_Lod.h"
#include "../Gfx/Gfx_DrawBatch.h"
#include "../Gfx/Gfx_DrawExtract.h"
#include "../Gfx/Gfx_EntityGpuRecord.h"
#include "../Gfx/Gfx_FrameDrawStream.h"
#include "../Gfx/Gfx_RenderPacket.h"
#include "../Gfx/Gfx_RenderPipeline.h"
#include "../Gfx/Gfx_RenderPreset.h"
#include "../Gfx/Gfx_ShaderPermutation.h"
#include "../Gfx/Lighting/Gfx_ClusterLighting.h"
#include "../Gfx/Lighting/Gfx_DdgiScene.h"
#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Gfx/Lighting/Gfx_LightingMath.h"
#include "../Gfx/PostEffect/Gfx_TemporalJitter.h"
#include "../Gfx/Scene/Gfx_SceneSoA.h"
#include "../RenderContract/Gpu_ShadowObjectData.h"
#include "../RenderCore/Vk_DescriptorPolicy.h"
#include "../RenderCore/Vk_DeviceCapabilities.h"
#include "../RenderCore/Vk_RhiBackend.h"
#include "../RenderCore/Vk_RhiConversions.h"
#include "../RenderCore/Vk_RhiDevice.h"
#include "../RenderCore/Vk_StagingRing.h"
#include "../RenderCore/Vk_SubmissionTimeline.h"
#include "../Rhi/Rhi_CommandList.h"
#include "../Rhi/Rhi_Device.h"
#include "../Util/Util_EngineConfig.h"
#include "../Util/Util_ResolvePath.h"
#include "../Util/Util_WorkerPool.h"

#include <vulkan/vulkan.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_set>
#include <vector>

#if defined( _WIN32 )
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace {

int gFailures = 0;

void Expect( bool aCondition, const char* aMessage ) {
    if ( !aCondition ) {
        std::cerr << "[FAIL] " << aMessage << '\n';
        std::cerr.flush();
        ++gFailures;
    }
}

std::filesystem::path FindRepoRootFromExe() {
    std::filesystem::path dir = std::filesystem::absolute( std::filesystem::path( "." ) );
#if defined( _WIN32 )
    wchar_t modulePath[ MAX_PATH ]{};
    if ( GetModuleFileNameW( nullptr, modulePath, MAX_PATH ) != 0 ) {
        dir = std::filesystem::path( modulePath ).parent_path();
    }
#endif
    for ( int i = 0; i < 12; ++i ) {
        if ( std::filesystem::exists( dir / "VulkanDesktop.sln" ) ) {
            return dir;
        }
        if ( !dir.has_parent_path() || dir == dir.parent_path() ) {
            break;
        }
        dir = dir.parent_path();
    }
    return {};
}

Util_EngineConfig LoadConfigFromArgv( int aArgc, char** aArgv ) {
    Util_EngineConfig config;
    config.LoadFromArgv( aArgc, aArgv );
    return config;
}

void InitTestConfig( const std::filesystem::path& aRepoRoot, Util_EngineConfig& aOutConfig ) {
    static std::vector< char > rootArgStorage;
    const std::string          rootStr = aRepoRoot.string();
    rootArgStorage.assign( rootStr.begin(), rootStr.end() );
    rootArgStorage.push_back( '\0' );

    static char arg0[] = "GfxTests";
    static char arg1[] = "--asset-root";
    char*       arg2   = rootArgStorage.data();

    char* argv[] = { arg0, arg1, arg2 };
    aOutConfig.LoadFromArgv( 3, argv );
    Gfx_ShaderPermutation::Initialize( UtilResolvePath::Resolve( aOutConfig, Gfx_ShaderPermutation::kRegistryLogicalPath ) );
    Gfx_ShaderPermutation::SetActiveByName( aOutConfig.GetShaderPermutationName() );
}

void TestConfigPrecedence( const std::filesystem::path& aRepoRoot ) {
    const std::filesystem::path jsonPath = aRepoRoot / "Config" / "engine.gfxtests_precedence.json";
    {
        std::ofstream out( jsonPath );
        if ( !out.is_open() ) {
            Expect( false, "config precedence: write temp json" );
            return;
        }
        out << R"({ "vsync": true, "assetRoot": "" })";
    }

    static std::vector< char > configPathStorage;
    const std::string          configStr = jsonPath.string();
    configPathStorage.assign( configStr.begin(), configStr.end() );
    configPathStorage.push_back( '\0' );

    static std::vector< char > rootArgStorage;
    const std::string          rootStr = aRepoRoot.string();
    rootArgStorage.assign( rootStr.begin(), rootStr.end() );
    rootArgStorage.push_back( '\0' );

    static char arg0[]          = "GfxTests";
    static char argConfigFlag[] = "--config";
    static char argNoVsync[]    = "--no-vsync";
    static char argAssetFlag[]  = "--asset-root";

    {
        char*             argv[]   = { arg0, argConfigFlag, configPathStorage.data() };
        Util_EngineConfig fromJson = LoadConfigFromArgv( 3, argv );
        Expect( fromJson.GetVsync(), "config precedence: json vsync true" );
    }

    {
        char*             argv[]   = { arg0, argConfigFlag, configPathStorage.data(), argNoVsync };
        Util_EngineConfig cliVsync = LoadConfigFromArgv( 4, argv );
        Expect( !cliVsync.GetVsync(), "config precedence: CLI --no-vsync wins" );
    }

    {
        char*             argAsset = rootArgStorage.data();
        char*             argv[]   = { arg0, argConfigFlag, configPathStorage.data(), argAssetFlag, argAsset };
        Util_EngineConfig cliRoot  = LoadConfigFromArgv( 5, argv );
        Expect( cliRoot.GetAssetRoot() == std::filesystem::weakly_canonical( aRepoRoot ), "config precedence: CLI --asset-root wins" );
    }

    std::error_code ec;
    std::filesystem::remove( jsonPath, ec );
}

glm::mat4 Mat4FromColumnMajor( const float ( &aValues )[ 16 ] ) {
    return glm::make_mat4( aValues );
}

void PopulateDemoSceneSoA( Gfx_SceneSoA& aScene ) {
    aScene.Clear();

    struct EntitySpec {
        uint32_t        myLogicalMesh;
        uint32_t        myMaterial;
        Gfx_RenderFlags myFlags;
        float           myTransform[ 16 ];
    };

    // Material ids follow demo.json materials[] order: viking=0, monkey=1, transparent=2, rock=3, grass=4, metal=5, wood=6.
    const EntitySpec entities[] = {
        { 0, 0, Gfx_RenderOpaque, { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -4, 0, 0, 1 } },
        { 1, 1, Gfx_RenderOpaque, { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 4, 0, 0, 1 } },
        { 1, 2, Gfx_RenderTransparent, { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1.5f, 1 } },
        { 2, 4, Gfx_RenderOpaque, { 4, 0, 0, 0, 0, 4, 0, 0, 0, 0, 4, 0, -6, 0, -1, 1 } },
        { 2, 4, Gfx_RenderOpaque, { 4, 0, 0, 0, 0, 4, 0, 0, 0, 0, 4, 0, 0, 0, -16, 1 } },
        { 3, 3, Gfx_RenderOpaque, { 3, 0, 0, 0, 0, 3, 0, 0, 0, 0, 3, 0, 0, 0, -6.5f, 1 } },
        { 4, 6, Gfx_RenderOpaque, { 3, 0, 0, 0, 0, 3, 0, 0, 0, 0, 3, 0, -3, 0, -4, 1 } },
        { 5, 5, Gfx_RenderOpaque, { 2.5f, 0, 0, 0, 0, 2.5f, 0, 0, 0, 0, 2.5f, 0, 3, 0, -4, 1 } },
        { 6, 4, Gfx_RenderOpaque, { 2.5f, 0, 0, 0, 0, 2.5f, 0, 0, 0, 0, 2.5f, 0, 6.5f, 0, -3, 1 } },
    };

    for ( const EntitySpec& spec : entities ) {
        aScene.AllocEntity( spec.myLogicalMesh, spec.myMaterial, Mat4FromColumnMajor( spec.myTransform ), 0xFFFFFFFFu, spec.myFlags );
    }
}

Gfx_CullViewParams MakePerspectiveView( const glm::vec3& aEye, const glm::vec3& aCenter, float aFovDegrees, float aAspect ) {
    const glm::vec3 up{ 0.0f, 0.0f, 1.0f };

    Gfx_CullViewParams view{};
    view.myView = glm::lookAt( aEye, aCenter, up );
    view.myProj = glm::perspective( glm::radians( aFovDegrees ), aAspect, 0.1f, 200.0f );
    view.myProj[ 1 ][ 1 ] *= -1.0f;
    return view;
}

Gfx_CullViewParams BuildDemoOverviewView() {
    return MakePerspectiveView( glm::vec3( 10.0f, 8.0f, 10.0f ), glm::vec3( 0.0f, 0.0f, -4.0f ), 50.0f, 1600.0f / 1200.0f );
}

// Tight FOV on viking room — distant demo entities (e.g. slot 4 @ z=-16) should fail frustum cull.
Gfx_CullViewParams BuildDemoCloseVikingView() {
    return MakePerspectiveView( glm::vec3( -3.5f, 0.5f, 1.0f ), glm::vec3( -4.0f, 0.0f, 0.0f ), 35.0f, 1600.0f / 1200.0f );
}

void TestSoAGeneration() {
    Gfx_SceneSoA scene;
    const auto   id1 = scene.AllocEntity( 0, 0, glm::mat4( 1.0f ) );
    Expect( scene.IsAlive( id1 ), "SoA: id1 alive" );

    Expect( scene.FreeEntity( id1 ), "SoA: free id1" );
    Expect( !scene.IsAlive( id1 ), "SoA: stale id1 not alive" );

    const auto id2 = scene.AllocEntity( 1, 1, glm::mat4( 1.0f ) );
    Expect( scene.IsAlive( id2 ), "SoA: id2 alive after slot reuse" );
    Expect( id2.myIndex == id1.myIndex, "SoA: reused slot index" );
    Expect( id2.myGeneration != id1.myGeneration, "SoA: generation bumped on reuse" );
}

void TestTransparentSortStableUnderRotation() {
    Gfx_SceneSoA scene;

    const glm::mat4 nearTransform = glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, 0.0f, 3.0f ) );
    const glm::mat4 farTransform  = glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, 0.0f, 8.0f ) );
    scene.AllocEntity( 0, 0, nearTransform, 0xFFFFFFFFu, Gfx_RenderTransparent );
    scene.AllocEntity( 0, 0, farTransform, 0xFFFFFFFFu, Gfx_RenderTransparent );

    Gfx_Bounds offsetLocalBounds{};
    offsetLocalBounds.myMin = glm::vec3( 0.0f );
    offsetLocalBounds.myMax = glm::vec3( 1.0f );
    scene.SetLocalBoundsForSlot( 0, offsetLocalBounds );
    scene.SetLocalBoundsForSlot( 1, offsetLocalBounds );

    const glm::mat4 view = glm::lookAt( glm::vec3( 0.0f, 0.0f, 0.0f ), glm::vec3( 0.0f, 0.0f, 1.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );

    auto sortTransparentDraws = [ & ]( const glm::mat4& aNearTransform, const glm::mat4& aFarTransform ) {
        scene.SetWorldTransform( 0, aNearTransform );
        scene.SetWorldTransform( 1, aFarTransform );

        Gfx_FrameExtract   extract{};
        Gfx_CullViewParams viewParams{};
        viewParams.myView          = view;
        viewParams.myProj          = glm::mat4( 1.0f );
        viewParams.myViewLayerMask = 0xFFFFFFFFu;
        Gfx_ExtractDrawInstances( scene, viewParams, 1, extract );
        Gfx_SortTransparentDrawInstances( extract.myTransparent, scene, view );
        return extract.myTransparent.myDrawInstances;
    };

    const auto referenceOrder = sortTransparentDraws( nearTransform, farTransform );
    Expect( referenceOrder.size() == 2, "transparent sort: expected two draws" );
    Expect( referenceOrder.front().myEntityIndex == 1, "transparent sort: farther entity first (back-to-front)" );

    const glm::mat4 rotatedNear  = nearTransform * glm::rotate( glm::mat4( 1.0f ), glm::radians( 90.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
    const auto      rotatedOrder = sortTransparentDraws( rotatedNear, farTransform );
    Expect( rotatedOrder.size() == 2, "transparent sort: rotated case count" );
    Expect( rotatedOrder[ 0 ].myEntityIndex == referenceOrder[ 0 ].myEntityIndex && rotatedOrder[ 1 ].myEntityIndex == referenceOrder[ 1 ].myEntityIndex,
            "transparent sort stable when entity rotates around pivot (bounds-center eye Z)" );
}

void TestDirectionalLightViewOrientation() {
    const glm::vec3 sunDir = glm::normalize( glm::vec3( 0.3f, 0.2f, 0.9f ) );
    const glm::vec3 focus( 5.0f, -2.0f, 1.0f );

    const glm::mat4 lightView = Gfx_LightingMath::Gfx_ComputeDirectionalLightView( sunDir, focus, 64.0f );

    // Scene-side point (opposite sun) must lie in front of the light camera so depth is captured along incoming light.
    const glm::vec3 sceneSide      = focus - sunDir * 80.0f;
    const float     sceneSideViewZ = ( lightView * glm::vec4( sceneSide, 1.0f ) ).z;
    Expect( sceneSideViewZ < 0.0f, "scene-side point should be in front of directional light view" );

    // A point beyond the virtual light eye (sun side) should be behind the camera.
    const glm::vec3 beyondEye      = focus + sunDir * 80.0f;
    const float     beyondEyeViewZ = ( lightView * glm::vec4( beyondEye, 1.0f ) ).z;
    Expect( beyondEyeViewZ > 0.0f, "point beyond light eye should be behind directional light view" );
}

void TestVulkanViewportClipZContract() {
    const glm::mat4 offCenter = Gfx_LightingMath::Gfx_MakeVulkanOrthoReverseZ( -2.f, 6.f, 3.f, 9.f, 1.f, 20.f );
    const glm::vec4 center    = offCenter * glm::vec4( 2.f, 6.f, -10.f, 1.f );
    const glm::vec4 top       = offCenter * glm::vec4( 2.f, 9.f, -10.f, 1.f );
    Expect( std::abs( center.x ) < 1e-5f && std::abs( center.y ) < 1e-5f, "off-center ortho midpoint stays at clip XY zero after Y flip" );
    Expect( std::abs( top.y + 1.f ) < 1e-5f, "off-center ortho top maps to Vulkan clip Y -1" );
    // Vulkan viewport: z_fb = z_ndc * (maxDepth - minDepth) + minDepth. Default range [0,1] ⇒ identity.
    Expect( Gfx_LightingMath::Gfx_ClipZToFramebufferDepth( 0.0f ) == 0.0f, "viewport [0,1]: clip 0 -> fb 0" );
    Expect( Gfx_LightingMath::Gfx_ClipZToFramebufferDepth( 0.5f ) == 0.5f, "viewport [0,1]: clip 0.5 -> fb 0.5" );
    Expect( Gfx_LightingMath::Gfx_ClipZToFramebufferDepth( 1.0f ) == 1.0f, "viewport [0,1]: clip 1 -> fb 1" );
    Expect( Gfx_LightingMath::Gfx_ClipZToFramebufferDepth( 0.25f, 0.0f, 1.0f ) == 0.25f, "explicit [0,1] range" );

    // Anti-regression: OpenGL-style Z remap must NOT be used for Vulkan ZO clip Z.
    constexpr float kOpenGlRemapMid = 0.5f * 0.5f + 0.5f;  // 0.75
    Expect( Gfx_LightingMath::Gfx_ClipZToFramebufferDepth( 0.5f ) != kOpenGlRemapMid, "must not apply OpenGL clipZ*0.5+0.5" );
    Expect( Gfx_LightingMath::Gfx_MapClipZToShadowCompareDepth( 0.5f ) == Gfx_LightingMath::Gfx_ClipZToFramebufferDepth( 0.5f ),
            "shadow compare depth matches framebuffer depth helper" );

    // Non-default viewport range still uses the linear Vulkan formula (not OpenGL remap).
    Expect( Gfx_LightingMath::Gfx_ClipZToFramebufferDepth( 0.5f, 0.0f, 2.0f ) == 1.0f, "custom depth range mid" );
}

void TestDirectionalShadowSetupForSmallScene() {
    const glm::vec3 defaultSun = Gfx_LightingMath::Gfx_DefaultSunDirectionTowardLight();
    Expect( defaultSun.z > 0.5f, "default sun should be mostly overhead (+Z) for Z-up scenes" );

    Gfx_Bounds scene{};
    scene.myMin = glm::vec3( -0.08f, -0.12f, 0.0f );
    scene.myMax = glm::vec3( 0.08f, 0.12f, 0.16f );

    constexpr uint32_t                                 shadowMapSize = 2048u;
    const Gfx_LightingMath::Gfx_DirectionalShadowSetup setup         = Gfx_LightingMath::Gfx_ComputeKhronosDirectionalShadowSetup( defaultSun, scene, shadowMapSize );

    Expect( setup.myLightSpaceDepthRange < 2.0f, "Sponza-scale shadow ortho depth range should stay scene-sized" );

    const float bias = Gfx_LightingMath::Gfx_ComputeShadowDepthBiasConstant( setup.myLightSpaceDepthRange );
    Expect( bias == -1.4f, "directional shadow depth bias should use Khronos fixed constant" );

    const Gfx_LightingMath::Gfx_DirectionalShadowSetup setupAgain = Gfx_LightingMath::Gfx_ComputeKhronosDirectionalShadowSetup( defaultSun, scene, shadowMapSize );
    Expect( setup.myLightViewProj == setupAgain.myLightViewProj, "scene-only shadow matrix must be stable across recomputation" );

    // Reverse-Z ZO: receiver near the light-facing scene side -> clipZ ~1; far side along -sun -> clipZ closer to 0.
    const glm::vec3 focusCenter = Gfx_BoundsCenter( scene );
    const glm::vec3 nearLit     = focusCenter + defaultSun * 0.02f;
    const glm::vec3 farLit      = focusCenter - defaultSun * 0.12f;
    const auto      clipZOf     = [ & ]( const glm::vec3& p ) {
        const glm::vec4 clip = setup.myLightViewProj * glm::vec4( p, 1.0f );
        return clip.z / clip.w;
    };
    const float nearClipZ = clipZOf( nearLit );
    const float farClipZ  = clipZOf( farLit );
    Expect( nearClipZ > 0.5f && nearClipZ <= 1.0f + 1e-3f, "reverse-Z ZO: sun-side point maps toward clipZ 1" );
    Expect( farClipZ >= -1e-3f && farClipZ < nearClipZ, "reverse-Z ZO: opposite-sun point has smaller clipZ than sun-side" );
    Expect( Gfx_LightingMath::Gfx_MapClipZToShadowCompareDepth( nearClipZ ) == nearClipZ, "compare depth identity for ZO clip Z" );
}

void TestSunElevationShadowGate() {
    const glm::vec3 overheadSun = Gfx_LightingMath::Gfx_DefaultSunDirectionTowardLight();
    const glm::vec3 belowSun    = glm::normalize( glm::vec3( 0.0f, 0.0f, -1.0f ) );

    Expect( Gfx_LightingMath::Gfx_IsSunElevationValidForShadows( overheadSun ), "overhead sun valid for shadow compare" );
    Expect( !Gfx_LightingMath::Gfx_IsSunElevationValidForShadows( belowSun ), "below-horizon sun rejected for shadow compare" );
    Expect( Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( true, overheadSun ), "shadows enabled + overhead sun compares" );
    Expect( !Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( true, belowSun ), "shadows enabled + below sun skips compare" );
    Expect( !Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( false, overheadSun ), "shadows disabled skips compare" );

    Gfx_LightingSettings settings{};
    settings.myShadowsEnabled         = true;
    settings.myIblEnabled             = true;
    const Gpu_LightingGlobals globals = Gfx_BuildLightingGlobals( settings, { glm::mat4( 1.0f ) }, glm::vec4( 0.0f, 0.0f, 0.0f, 1.0f ), 0.0f, belowSun, 2048u );
    Expect( globals.myShadowParams.z == 0.0f, "below-horizon sun clears shadow compare flag" );
    Expect( globals.myShadowParams.w > 0.0f, "shadow PCF texel stride uploaded" );
    Expect( globals.myCascadeSplits.w == 1.0f, "default cascade count uploaded" );
    Expect( sizeof( Gpu_LightingGlobals ) == 352u, "Gpu_LightingGlobals std140 size" );
}

void TestShadowObjectDataContract() {
    Expect( sizeof( Gpu_ShadowObjectData ) == 64, "Gpu_ShadowObjectData std430 size" );
    Expect( alignof( Gpu_ShadowObjectData ) >= 16, "Gpu_ShadowObjectData alignment" );
}

void TestCsmSetup() {
    const glm::vec3 defaultSun = Gfx_LightingMath::Gfx_DefaultSunDirectionTowardLight();

    Gfx_Bounds scene{};
    scene.myMin = glm::vec3( -8.0f, -4.0f, 0.0f );
    scene.myMax = glm::vec3( 8.0f, 4.0f, 6.0f );

    Gfx_LightingMath::Gfx_CsmParams params{};
    params.myCascadeCount = 4u;
    params.mySplitLambda  = 0.65f;
    params.myNearPlane    = 0.1f;
    params.myFarPlane     = 80.0f;
    params.myAspect       = 16.0f / 9.0f;
    params.myFovDegrees   = 60.0f;

    const glm::vec3 eye    = glm::vec3( 0.0f, -12.0f, 2.5f );
    const glm::vec3 center = glm::vec3( 0.0f, 0.0f, 2.0f );
    const glm::vec3 up     = glm::vec3( 0.0f, 0.0f, 1.0f );
    const glm::mat4 view   = glm::lookAt( eye, center, up );

    const Gfx_LightingMath::Gfx_CsmSetup setup = Gfx_LightingMath::Gfx_ComputeCsmSetup( defaultSun, scene, eye, view, params, 2048u );

    Expect( setup.myCascadeSplits.w == 4.0f, "CSM setup reports 4 cascades" );
    const Gpu_LightingGlobals globals = Gfx_BuildLightingGlobals( Gfx_LightingSettings{}, setup, 0.0f, defaultSun );
    Expect( globals.myShadowExtra.x == params.myFarPlane, "CSM shadow distance uploaded" );
    Expect( globals.myCascadeTexelSize.x > 0.0f, "CSM world texel size uploaded" );
    Expect( setup.myCascadeSplits.x > params.myNearPlane && setup.myCascadeSplits.x < params.myFarPlane, "CSM split0 in (near,far)" );
    Expect( setup.myCascadeSplits.y > setup.myCascadeSplits.x, "CSM splits monotonic" );
    Expect( setup.myCascadeSplits.z > setup.myCascadeSplits.y, "CSM splits monotonic z" );

    for ( uint32_t i = 0; i < 4u; ++i ) {
        Expect( setup.myLightViewProj[ i ] != glm::mat4( 0.0f ), "CSM cascade matrix non-zero" );
    }

    params.myCascadeCount                       = 1u;
    const Gfx_LightingMath::Gfx_CsmSetup single = Gfx_LightingMath::Gfx_ComputeCsmSetup( defaultSun, scene, eye, view, params, 2048u );
    Expect( single.myCascadeSplits.w == 1.0f, "single-cascade path valid" );
    Expect( single.myLightViewProj[ 0 ] != glm::mat4( 0.0f ), "single cascade matrix set" );

    params.myCascadeCount                     = 2u;
    const Gfx_LightingMath::Gfx_CsmSetup dual = Gfx_LightingMath::Gfx_ComputeCsmSetup( defaultSun, scene, eye, view, params, 1024u );
    Expect( dual.myCascadeSplits.w == 2.0f, "dual-cascade reports count 2" );
    Expect( dual.myCascadeSplits.x > params.myNearPlane && dual.myCascadeSplits.x < params.myFarPlane, "dual split0 in (near,far)" );
    Expect( dual.myLightViewProj[ 0 ] != glm::mat4( 0.0f ) && dual.myLightViewProj[ 1 ] != glm::mat4( 0.0f ), "dual cascade matrices set" );

    // OpenGL RH perspective lens extract (camera uses GLM perspective + Y flip only).
    glm::mat4 proj = glm::perspective( glm::radians( 70.0f ), 16.0f / 9.0f, 0.1f, 256.0f );
    proj[ 1 ][ 1 ] *= -1.0f;
    float nearP  = 0.0f;
    float farP   = 0.0f;
    float fovD   = 0.0f;
    float aspect = 0.0f;
    Gfx_LightingMath::Gfx_ExtractPerspectiveLensFromProj( proj, nearP, farP, fovD, aspect );
    Expect( std::abs( nearP - 0.1f ) < 0.02f, "lens extract near ~0.1" );
    Expect( std::abs( farP - 256.0f ) < 2.0f, "lens extract far ~256" );
    Expect( farP > nearP, "lens extract far > near" );

    // The first cascade must agree with a frustum built directly from world-space lookAt axes.
    const glm::vec3 obliqueEye( 7.f, -10.f, 8.f );
    const glm::vec3 obliqueCenter( 0.f );
    const glm::mat4 obliqueView  = glm::lookAt( obliqueEye, obliqueCenter, up );
    const glm::vec3 worldForward = glm::normalize( obliqueCenter - obliqueEye );
    const glm::vec3 worldRight   = glm::normalize( glm::cross( worldForward, up ) );
    const glm::vec3 worldUp      = glm::cross( worldRight, worldForward );
    const auto      oblique      = Gfx_LightingMath::Gfx_ComputeCsmSetup( defaultSun, scene, obliqueEye, obliqueView, params, 1024u );
    const auto      corners =
        Gfx_LightingMath::Gfx_ComputeCameraFrustumSliceCorners( obliqueEye, worldForward, worldRight, worldUp, params.myAspect,
                                                                std::tan( glm::radians( params.myFovDegrees ) * 0.5f ), params.myNearPlane, oblique.myCascadeSplits.x );
    glm::vec3 sliceCenter( 0.f );
    for ( const auto& corner : corners )
        sliceCenter += corner / 8.f;
    const auto expected = Gfx_LightingMath::Gfx_ComputeCascadeShadowMatrix( defaultSun, scene, corners, sliceCenter, 1024u );
    for ( int column = 0; column < 4; ++column ) {
        for ( int row = 0; row < 4; ++row ) {
            Expect( std::abs( oblique.myLightViewProj[ 0 ][ column ][ row ] - expected.myLightViewProj[ column ][ row ] ) < 0.002f,
                    "CSM uses inverse view rotation for world-space frustum corners" );
        }
    }
}

void TestCsmWorldGridStability() {
    Gfx_Bounds scene{};
    scene.myMin = glm::vec3( -500, -500, -50 );
    scene.myMax = glm::vec3( 500, 500, 100 );
    Gfx_LightingMath::Gfx_CsmParams params{};
    params.myCascadeCount = 4;
    params.myFarPlane     = 100;
    const glm::vec3 sun   = glm::normalize( glm::vec3( 0.3f, -0.6f, 1 ) );
    const glm::vec3 eye( 3, -5, 2 );
    const glm::vec3 forward = glm::normalize( glm::vec3( 1, 2, -0.1f ) );
    const glm::vec3 worldPoint( 2, 1, 0 );
    const auto      reference = Gfx_LightingMath::Gfx_ComputeCsmSetup( sun, scene, eye, glm::lookAt( eye, eye + forward, glm::vec3( 0, 0, 1 ) ), params, 1024 );

    for ( int sample = 1; sample <= 32; ++sample ) {
        const glm::vec3 movedEye       = eye + glm::vec3( sample * 0.003f, sample * 0.002f, 0 );
        const glm::vec3 rotatedForward = glm::normalize( glm::vec3( 1 + sample * 0.01f, 2, -0.1f ) );
        const auto translated = Gfx_LightingMath::Gfx_ComputeCsmSetup( sun, scene, movedEye, glm::lookAt( movedEye, movedEye + forward, glm::vec3( 0, 0, 1 ) ), params, 1024 );
        const auto rotated    = Gfx_LightingMath::Gfx_ComputeCsmSetup( sun, scene, eye, glm::lookAt( eye, eye + rotatedForward, glm::vec3( 0, 0, 1 ) ), params, 1024 );

        for ( int cascade = 0; cascade < 4; ++cascade ) {
            const glm::vec2 before      = glm::vec2( reference.myLightViewProj[ cascade ] * glm::vec4( worldPoint, 1 ) );
            const glm::vec2 after       = glm::vec2( translated.myLightViewProj[ cascade ] * glm::vec4( worldPoint, 1 ) );
            const glm::vec2 texelMotion = ( after - before ) * 512.0f;
            Expect( glm::length( texelMotion - glm::round( texelMotion ) ) < 0.005f, "CSM translation moves the world grid by whole shadow texels" );

            for ( int column = 0; column < 3; ++column ) {
                for ( int row = 0; row < 3; ++row ) {
                    Expect( std::abs( reference.myLightViewProj[ cascade ][ column ][ row ] - rotated.myLightViewProj[ cascade ][ column ][ row ] ) < 1e-6f,
                            "CSM rotation preserves footprint scale and light basis" );
                }
            }
        }
    }
}

void TestEntityGpuRecordSync() {
    Gfx_SceneSoA scene;

    const glm::mat4 worldTransform = glm::translate( glm::mat4( 1.0f ), glm::vec3( 1.0f, 0.0f, 0.0f ) );
    const auto      id             = scene.AllocEntity( 2, 3, worldTransform );

    Gfx_Bounds localBounds{};
    localBounds.myMin = glm::vec3( -1.0f );
    localBounds.myMax = glm::vec3( 1.0f );
    scene.SetLocalBoundsForSlot( id.myIndex, localBounds );

    Gpu_EntityRecord record{};
    Gfx_FillEntityGpuRecord( record, scene, id.myIndex, 99 );

    Expect( record.myLayerMask != 0, "entity record: active slot has layer mask" );
    Expect( record.myLogicalMeshId == 2, "entity record: logical mesh id" );
    Expect( record.myMaterialId == 3, "entity record: material id" );
    Expect( record.myIndirect.indexCount == 99, "entity record: index count" );
    Expect( record.myBoundsMin.x == 0.0f && record.myBoundsMax.x == 2.0f, "entity record: world AABB synced from SoA" );

    scene.FreeEntity( id );
    Gfx_FillEntityGpuRecord( record, scene, id.myIndex, 99 );
    Expect( record.myLayerMask == 0, "entity record: freed slot cleared" );
}

void TestEntityIndirectSlot() {
    const uint32_t viewBase = 128;
    const uint32_t entity   = 5;
    Expect( Gfx_ComputeEntityIndirectSlot( viewBase, entity ) == viewBase + entity, "entity indirect slot matches outputBaseSlot + entity" );
    Expect( Gfx_ComputeEntityIndirectSlot( 0, 0 ) == 0, "entity indirect slot zero base" );
}

void TestCpuGpuCullParity( const Gfx_SceneSoA& aScene, const Gfx_CullViewParams& aView, const char* aCaseName ) {
    if ( Gfx_AreCpuGpuCullVisibleSlotsEqual( aScene, aView ) ) {
        return;
    }

    std::vector< uint32_t > cpuSlots;
    std::vector< uint32_t > gpuSlots;
    Gfx_CollectCpuCullVisibleSlots( aScene, aView, cpuSlots );
    Gfx_CollectGpuCullVisibleSlots( aScene, aView, gpuSlots );
    std::cerr << "[FAIL] cpu/gpu cull parity (" << aCaseName << "): cpu=" << cpuSlots.size() << " gpu=" << gpuSlots.size() << '\n';
    std::cerr.flush();
    ++gFailures;
}

void TestCpuGpuCullParityDemoViews() {
    Gfx_SceneSoA scene;
    PopulateDemoSceneSoA( scene );

    TestCpuGpuCullParity( scene, BuildDemoOverviewView(), "cpu/gpu cull parity: demo overview (all visible)" );

    const Gfx_CullViewParams closeView = BuildDemoCloseVikingView();
    std::vector< uint32_t >  culledCpu;
    Gfx_CollectCpuCullVisibleSlots( scene, closeView, culledCpu );
    Expect( culledCpu.size() < scene.GetActiveCount(), "cpu/gpu cull parity: close view culls some entities" );
    TestCpuGpuCullParity( scene, closeView, "cpu/gpu cull parity: demo close viking view" );
}

void TestCpuGpuCullParityLayerMask() {
    Gfx_SceneSoA scene;
    scene.AllocEntity( 0, 0, glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, 0.0f, 2.0f ) ), 0x00000001u, Gfx_RenderOpaque );
    scene.AllocEntity( 0, 0, glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, 0.0f, 4.0f ) ), 0x00000002u, Gfx_RenderOpaque );

    Gfx_CullViewParams view = MakePerspectiveView( glm::vec3( 0.0f, -6.0f, 3.0f ), glm::vec3( 0.0f, 0.0f, 3.0f ), 60.0f, 1.0f );
    view.myViewLayerMask    = 0x00000002u;

    std::vector< uint32_t > visible;
    Gfx_CollectCpuCullVisibleSlots( scene, view, visible );
    Expect( visible.size() == 1 && visible.front() == 1u, "cpu/gpu cull parity: layer mask leaves one slot" );
    TestCpuGpuCullParity( scene, view, "cpu/gpu cull parity: layer mask filter" );
}

void TestLodGpuEntityRecordParity() {
    Gfx_SceneSoA scene;
    // Near entity: logical mesh 0 → LOD 0 (mesh 10). Far entity: logical mesh 0 → LOD 1 (mesh 20).
    scene.AllocEntity( 0, 0, glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, 0.0f, 2.0f ) ) );
    scene.AllocEntity( 0, 0, glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, 0.0f, 40.0f ) ) );

    Gfx_LodTable lodTable;
    Gfx_LodChain chain{};
    chain.myMeshIds            = { 10, 20 };
    chain.myDistanceThresholds = { 15.0f };
    lodTable.SetChain( 0, std::move( chain ) );

    const glm::vec3    eye{ 0.0f, -5.0f, 2.0f };
    Gfx_CullViewParams view = MakePerspectiveView( eye, glm::vec3( 0.0f, 0.0f, 2.0f ), 60.0f, 1.0f );

    Gfx_LodState     cpuLodState;
    Gfx_FrameExtract extract{};
    Gfx_ExtractDrawInstances( scene, view, 1, extract );
    Gfx_ApplyLodToFrameExtract( scene, eye, lodTable, cpuLodState, extract );

    Expect( extract.myOpaque.myDrawInstances.size() == 2, "lod gpu parity: two extracted draws" );

    Gfx_EntityRecordLodParams entityLod{};
    entityLod.myLodEnabled = true;
    entityLod.myCameraEye  = eye;
    entityLod.myLodTable   = &lodTable;
    Gfx_LodState entityLodSnapshot;
    entityLod.myLodState = &entityLodSnapshot;

    Expect( Gfx_ResolveEntityRecordMeshId( scene, 0, entityLod ) == 10, "lod gpu parity: near slot selects LOD0 mesh" );
    Expect( Gfx_ResolveEntityRecordMeshId( scene, 1, entityLod ) == 20, "lod gpu parity: far slot selects LOD1 mesh" );

    for ( const Gfx_DrawInstance& draw : extract.myOpaque.myDrawInstances ) {
        const uint32_t resolvedMesh = Gfx_ResolveEntityRecordMeshId( scene, draw.myEntityIndex, entityLod );
        Expect( draw.myMeshId == resolvedMesh, "lod gpu parity: CPU draw mesh matches entity-record LOD resolve" );
    }
}

void TestGpuCullSkipsCpuFrustumCull() {
    Gfx_SceneSoA scene;
    PopulateDemoSceneSoA( scene );

    Gfx_LodTable              lodTable;
    Gfx_LodState              lodState;
    Gfx_FrameDrawStreamParams params{};
    params.myScene          = &scene;
    params.myView           = BuildDemoOverviewView();
    params.myCameraEye      = glm::vec3( 10.0f, 8.0f, 10.0f );
    params.myCameraView     = params.myView.myView;
    params.myLodTable       = &lodTable;
    params.myLodState       = &lodState;
    params.myGpuCullEnabled = true;

    Gfx_FrameDrawStreamOutput   out;
    Gfx_FrameDrawStreamLogState logs;
    Gfx_ResetFrameDrawStreamLogState( logs );
    Gfx_BuildFrameDrawStream( params, out, logs );

    Expect( out.myDrawCountBeforeCull == 9, "gpu cull mode: pre-cull draw count" );
    Expect( out.myExtract.myOpaque.myDrawInstances.size() + out.myExtract.myTransparent.myDrawInstances.size() == 9,
            "gpu cull mode: CPU frustum cull skipped (all extracted draws kept)" );

    params.myView = BuildDemoCloseVikingView();
    Gfx_BuildFrameDrawStream( params, out, logs );
    const size_t opaqueCount = out.myExtract.myOpaque.myDrawInstances.size();
    Expect( out.myShadowCasters.myDrawInstances.size() == opaqueCount, "GPU culling keeps all opaque candidates in the shadow slab" );
    params.myGpuCullEnabled = false;
    Gfx_BuildFrameDrawStream( params, out, logs );
    Expect( out.myShadowCasters.myDrawInstances.size() == opaqueCount, "camera culling preserves off-screen shadow casters" );
}

void TestDemoCullAndBatch() {
    Gfx_SceneSoA scene;
    PopulateDemoSceneSoA( scene );
    Expect( scene.GetActiveCount() == 9, "demo SoA entity count" );

    Gfx_LodTable              lodTable;
    Gfx_LodState              lodState;
    Gfx_FrameDrawStreamParams params{};
    params.myScene      = &scene;
    params.myView       = BuildDemoOverviewView();
    params.myCameraEye  = glm::vec3( 10.0f, 8.0f, 10.0f );
    params.myCameraView = params.myView.myView;
    params.myLodTable   = &lodTable;
    params.myLodState   = &lodState;

    Gfx_FrameDrawStreamOutput   out;
    Gfx_FrameDrawStreamLogState logs;
    Gfx_ResetFrameDrawStreamLogState( logs );
    Gfx_BuildFrameDrawStream( params, out, logs );

    const uint32_t visibleDraws = static_cast< uint32_t >( out.myExtract.myOpaque.myDrawInstances.size() + out.myExtract.myTransparent.myDrawInstances.size() );
    const uint32_t batchRuns    = static_cast< uint32_t >( out.myOpaqueBatchRuns.size() + out.myTransparentBatchRuns.size() );

    Expect( visibleDraws == 9, "demo visible draws after cull" );
    // Two tree entities share logical mesh + mat_grass → 7 opaque batch runs + 1 transparent (not 9 draw-sized runs).
    Expect( out.myOpaqueBatchRuns.size() == 7, "demo opaque batch runs" );
    Expect( out.myTransparentBatchRuns.size() == 1, "demo transparent batch run" );
    Expect( batchRuns == 8, "demo total batch runs (7+1)" );
    Expect( out.myExtract.myOpaque.myDrawInstances.size() == 8, "demo opaque draws" );
    Expect( out.myExtract.myTransparent.myDrawInstances.size() == 1, "demo transparent draws" );
}

void TestClusterIndexFromTile() {
    Expect( Gfx_ClusterLighting::ClusterIndexFromTile( 3, 5, 120, 68 ) == 3 + 5 * 120, "cluster index screen tile depth slice 0" );
    Expect( Gfx_ClusterLighting::ClusterIndexFromTile( 1, 2, 10, 8, 3 ) == 1 + 2 * 10 + 3 * 10 * 8, "cluster index with depth slice" );
}

void TestClusterGridCount() {
    const uint32_t tilesW = Gfx_ClusterLighting::TilesForExtent( 1920 );
    const uint32_t tilesH = Gfx_ClusterLighting::TilesForExtent( 1080 );
    Expect( tilesW == 120, "cluster tilesX for 1920px @16" );
    Expect( tilesH == 68, "cluster tilesY for 1080px @16" );
    Expect( Gfx_ClusterLighting::ClusterCount( 1920, 1080 ) == tilesW * tilesH * Gfx_ClusterLighting::kDepthSlices, "cluster count = tilesX * tilesY * depthSlices" );
    Expect( sizeof( Gpu_ClusterLightList ) == sizeof( uint32_t ) * ( 1 + Gfx_ClusterLighting::kMaxLightsPerCluster ), "Gpu_ClusterLightList std430 size" );
}

void TestSliceSceneAssets( const std::filesystem::path& aRepoRoot ) {
    const std::filesystem::path scenePath = aRepoRoot / "Data" / "Scenes" / "slice.json";
    std::ifstream               file( scenePath );
    Expect( file.good(), "slice.json readable" );
    if ( !file.good() ) {
        return;
    }

    nlohmann::json root = nlohmann::json::parse( file );
    Expect( root.value( "name", "" ) == "slice", "slice scene name" );
    Expect( root.contains( "objective" ) && root[ "objective" ].value( "type", "" ) == "reach", "slice reach objective" );
    Expect( root[ "entities" ].is_array() && root[ "entities" ].size() == 7, "slice entity count" );

    std::unordered_set< std::string > paths;
    auto                              addPath = [ & ]( const std::string& aPath ) {
        if ( !aPath.empty() ) {
            paths.insert( aPath );
        }
    };
    for ( const auto& mesh : root[ "meshes" ] ) {
        addPath( mesh.value( "path", "" ) );
    }
    for ( const auto& texture : root[ "textures" ] ) {
        addPath( texture.value( "path", "" ) );
    }
    const auto& lit = root[ "shaders" ][ "lit" ];
    addPath( lit.value( "vert", "" ) );
    addPath( lit.value( "frag", "" ) );

    for ( const std::string& path : paths ) {
        const std::filesystem::path full = aRepoRoot / std::filesystem::path( path );
        Expect( std::filesystem::exists( full ), ( "slice asset exists: " + path ).c_str() );
    }
}

void TestRenderPresetHybridDeferred() {
    Expect( Gfx_RenderPreset::IsHybridDeferred( "HybridDeferred" ), "HybridDeferred preset recognized" );
    Expect( !Gfx_RenderPreset::IsHybridDeferred( "ForwardLit" ), "ForwardLit is not hybrid deferred" );
    Expect( Gfx_RenderPreset::ToShaderPermutationName( "HybridDeferred" ) == "lit", "HybridDeferred maps to lit permutation for scene materials" );
    bool threw = false;
    try {
        ( void )Gfx_RenderPreset::ToShaderPermutationName( "NotAPreset" );
    }
    catch ( const std::exception& ) {
        threw = true;
    }
    Expect( threw, "unknown render preset throws" );
}

void TestHybridDeferredFramePlan() {
    Gfx_PipelineEnableFlags flags{};
    flags.myShadow              = true;
    flags.myGBuffer             = true;
    flags.myClusterBuild        = true;
    flags.myDepthPyramid        = true;
    flags.mySsr                 = true;
    flags.myAo                  = true;
    flags.myDdgiProbeUpdate     = false;
    flags.myShadowAoSoft        = false;
    flags.myDeferredTransparent = true;
    flags.myPost                = true;

    const Gfx_FramePlan plan = Gfx_RenderPipeline::BuildHybridDeferred( flags );
    Expect( plan.myNodes.size() == static_cast< size_t >( Gfx_PassId::Count ), "hybrid plan has all pass nodes" );
    Expect( plan.myOrdered.size() == plan.myNodes.size(), "ordered size matches nodes" );

    auto indexOf = [ & ]( Gfx_PassId aId ) -> size_t {
        for ( size_t i = 0; i < plan.myOrdered.size(); ++i ) {
            if ( plan.myOrdered[ i ] == aId ) {
                return i;
            }
        }
        return plan.myOrdered.size();
    };
    Expect( indexOf( Gfx_PassId::Shadow ) < indexOf( Gfx_PassId::GBuffer ), "Shadow before GBuffer" );
    Expect( indexOf( Gfx_PassId::GBuffer ) < indexOf( Gfx_PassId::ClusterBuild ), "GBuffer before ClusterBuild" );
    Expect( indexOf( Gfx_PassId::DepthPyramid ) < indexOf( Gfx_PassId::SSAO ), "DepthPyramid before AO" );
    Expect( indexOf( Gfx_PassId::DeferredTransparent ) < indexOf( Gfx_PassId::Post ), "Deferred before Post" );

    bool aoEnabled   = false;
    bool ddgiEnabled = false;
    for ( const Gfx_FramePlanNode& node : plan.myNodes ) {
        if ( node.myId == Gfx_PassId::SSAO ) {
            aoEnabled = node.myEnabled;
        }
        if ( node.myId == Gfx_PassId::DdgiProbeUpdate ) {
            ddgiEnabled = node.myEnabled;
        }
    }
    Expect( aoEnabled, "AO enable flag propagated" );
    Expect( !ddgiEnabled, "DDGI disabled flag propagated" );
}

void TestResolveEnableFlagsFromBuildInput() {
    Gfx_PipelineBuildInput input{};
    input.myLighting.myShadowsEnabled = true;
    input.myLighting.myDdgiEnabled    = true;
    input.myAo.myEnabled              = true;
    input.myAo.myContactSoftEnabled   = true;
    input.mySunDirectionTowardLight   = Gfx_LightingMath::Gfx_DefaultSunDirectionTowardLight();
    input.myReady.myShadowMap         = true;
    input.myReady.myDepthPyramid      = true;
    input.myReady.mySsr               = true;
    input.myReady.myAo                = true;
    input.myReady.myShadowAoSoft      = true;
    input.myReady.myDeferredLighting  = true;
    input.myReady.myPostHybridResolve = true;

    Gfx_PipelineEnableFlags flags = Gfx_RenderPipeline::ResolveEnableFlags( input );
    Expect( flags.myShadow, "shadow enabled when ready + sun valid" );
    Expect( flags.myAo, "AO enabled when settings+ready+HiZ" );
    Expect( flags.mySsr, "SSR enabled when ready+HiZ" );
    Expect( flags.myDdgiProbeUpdate, "DDGI when ready+settings" );
    Expect( flags.myShadowAoSoft, "soft when ready+contactSoft" );
    Expect( flags.myPost, "post when hybrid resolve ready" );

    input.myAo.myEnabled = false;
    flags                = Gfx_RenderPipeline::ResolveEnableFlags( input );
    Expect( !flags.myAo, "AO off when settings disabled" );

    input.myAo.myEnabled         = true;
    input.myReady.myDepthPyramid = false;
    flags                        = Gfx_RenderPipeline::ResolveEnableFlags( input );
    Expect( !flags.myAo, "AO off without HiZ readiness" );
    Expect( !flags.mySsr, "SSR off without HiZ readiness" );

    input.myReady.myDepthPyramid    = true;
    input.mySunDirectionTowardLight = glm::normalize( glm::vec3( 0.0f, 0.0f, -1.0f ) );
    flags                           = Gfx_RenderPipeline::ResolveEnableFlags( input );
    Expect( !flags.myShadow, "shadow off below-horizon sun" );
}

void TestTemporalHaltonJitter() {
    Expect( Gfx_TemporalJitter::Halton( 1u, 2u ) == 0.5f, "Halton(1,2) == 0.5" );
    Expect( std::abs( Gfx_TemporalJitter::Halton( 1u, 3u ) - ( 1.0f / 3.0f ) ) < 1e-6f, "Halton(1,3) == 1/3" );

    const glm::vec2 jitter0 = Gfx_TemporalJitter::SampleNdc( 0u, 1920u, 1080u );
    Expect( std::abs( jitter0.x ) < 1e-6f, "Halton index 0 x jitter centered at 0 NDC" );

    const glm::vec2 jitter1 = Gfx_TemporalJitter::SampleNdc( 1u, 1920u, 1080u );
    Expect( std::abs( jitter1.x ) > 1e-6f, "Halton index 1 x jitter non-zero" );

    glm::mat4       proj     = glm::perspective( glm::radians( 45.0f ), 16.0f / 9.0f, 0.1f, 100.0f );
    const glm::mat4 jittered = Gfx_TemporalJitter::ApplyToProjection( proj, jitter1 );
    Expect( jittered[ 2 ][ 0 ] != proj[ 2 ][ 0 ], "projection jitter modifies clip X" );
    Expect( jittered[ 2 ][ 1 ] != proj[ 2 ][ 1 ], "projection jitter modifies clip Y" );

    glm::mat4 vkProj = proj;
    vkProj[ 1 ][ 1 ] *= -1.0f;
    const glm::mat4 vkJittered = Gfx_TemporalJitter::ApplyToProjection( vkProj, jitter1 );
    const glm::vec4 viewCenter = glm::vec4( 0.0f, 0.0f, -5.0f, 1.0f );
    const auto      projectUv  = []( const glm::mat4& aProj, const glm::vec4& aViewPos ) {
        const glm::vec4 clip = aProj * aViewPos;
        return glm::vec2( clip ) / clip.w * 0.5f + glm::vec2( 0.5f );
    };
    const glm::vec2 uvBase      = projectUv( vkProj, viewCenter );
    const glm::vec2 uvJittered  = projectUv( vkJittered, viewCenter );
    const glm::vec2 jitterPx    = glm::vec2( jitter1.x * 1920.0f * 0.5f, jitter1.y * 1080.0f * 0.5f );
    const glm::vec2 screenDelta = ( uvJittered - uvBase ) * glm::vec2( 1920.0f, 1080.0f );
    Expect( glm::length( screenDelta - jitterPx ) < 1e-4f, "projection jitter screen displacement is +jitterPx in currUv-prevUv convention" );

    for ( const glm::mat4& projection : { proj, glm::ortho( -4.0f, 4.0f, -3.0f, 3.0f, 0.1f, 100.0f ) } ) {
        for ( float depth : { -1.0f, -10.0f, -50.0f } ) {
            const glm::vec4 point( 0.2f, -0.3f, depth, 1.0f );
            const glm::vec4 before       = projection * point;
            const glm::vec4 after        = Gfx_TemporalJitter::ApplyToProjection( projection, jitter1 ) * point;
            const glm::vec2 displacement = glm::vec2( after ) / after.w - glm::vec2( before ) / before.w;
            Expect( glm::length( displacement - jitter1 ) < 1e-6f, "raster jitter agrees with temporal pixel displacement at every depth" );
        }
    }
}

void TestRhiDeviceHeadlessConstruct() {
    Vk_RhiDevice rhi;
    rhi.SetEnableValidationLayers( false, {} );
    Expect( rhi.CreateInstanceHeadless(), "RhiDevice headless VkInstance create" );
    Expect( rhi.IsInstanceCreated(), "RhiDevice instance handle non-null" );
    if ( rhi.IsInstanceCreated() ) {
        vkDestroyInstance( rhi.myDeviceCtx.myInstance, nullptr );
        rhi.myDeviceCtx.myInstance = VK_NULL_HANDLE;
        Expect( !rhi.IsInstanceCreated(), "RhiDevice instance destroyed" );
    }
}

void TestRhiVulkanConversions() {
    const VkBufferUsageFlags bufferUsage = VkRhiConvert::ToVkBufferUsage( Rhi_BufferUsage::Storage | Rhi_BufferUsage::Indirect | Rhi_BufferUsage::TransferDst );
    Expect( ( bufferUsage & VK_BUFFER_USAGE_STORAGE_BUFFER_BIT ) != 0, "RHI storage usage maps to Vulkan" );
    Expect( ( bufferUsage & VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT ) != 0, "RHI indirect usage maps to Vulkan" );
    Expect( ( bufferUsage & VK_BUFFER_USAGE_TRANSFER_DST_BIT ) != 0, "RHI transfer-dst usage maps to Vulkan" );

    Expect( VkRhiConvert::ToVkFormat( Rhi_Format::RGBA16_Sfloat ) == VK_FORMAT_R16G16B16A16_SFLOAT, "RHI RGBA16 format maps to Vulkan" );
    Expect( VkRhiConvert::TightTexelSizeBytes( Rhi_Format::R8_Unorm ) == 1, "RHI R8 upload size" );
    Expect( VkRhiConvert::TightTexelSizeBytes( Rhi_Format::RG16_Sfloat ) == 4, "RHI RG16 upload size" );
    Expect( VkRhiConvert::TightTexelSizeBytes( Rhi_Format::RGBA16_Sfloat ) == 8, "RHI RGBA16 upload size" );
    Expect( VkRhiConvert::TightTexelSizeBytes( Rhi_Format::D32_Sfloat ) == 0, "generic texture upload rejects depth formats" );

    const VkPipelineStageFlags stages = VkRhiConvert::ToVkStage( Rhi_PipelineStage::ComputeShader | Rhi_PipelineStage::Transfer );
    Expect( ( stages & VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT ) != 0, "RHI compute stage maps to Vulkan" );
    Expect( ( stages & VK_PIPELINE_STAGE_TRANSFER_BIT ) != 0, "RHI transfer stage maps to Vulkan" );
}

void TestVulkanCapabilityTiers() {
    Expect( VkDeviceCapabilities::ChooseInstanceApiVersion( VK_API_VERSION_1_0 ) == VK_API_VERSION_1_0, "Vulkan 1.0 loader remains compatible" );
    Expect( VkDeviceCapabilities::ChooseInstanceApiVersion( VK_API_VERSION_1_1 ) == VK_API_VERSION_1_1, "Vulkan 1.1 loader remains compatible" );
    Expect( VkDeviceCapabilities::ChooseInstanceApiVersion( VK_MAKE_API_VERSION( 0, 1, 4, 7 ) ) == VK_API_VERSION_1_2,
            "instance version is capped by vendored Vulkan headers" );

    Expect( VkDeviceCapabilities::ClassifyApiTier( VK_API_VERSION_1_0 ) == Vk_ApiTier::Vulkan10, "Vulkan 1.0 capability tier" );
    Expect( VkDeviceCapabilities::ClassifyApiTier( VK_API_VERSION_1_1 ) == Vk_ApiTier::Vulkan11, "Vulkan 1.1 capability tier" );
    Expect( VkDeviceCapabilities::ClassifyApiTier( VK_MAKE_API_VERSION( 0, 1, 3, 0 ) ) == Vk_ApiTier::Vulkan12OrNewer, "Vulkan 1.2+ capability tier" );
    Expect( VkDeviceCapabilities::FormatApiVersion( VK_MAKE_API_VERSION( 0, 1, 2, 182 ) ) == "1.2.182", "Vulkan API version formatting" );
}

void TestDeferredDeletionQueue() {
    Vk_DeferredDeletionQueue queue;
    std::vector< int >       destroyed;

    // Insert deliberately out of order: collection follows completion values,
    // while callbacks with the same value keep registration order.
    queue.Retire( 3, [ &destroyed ]() { destroyed.push_back( 30 ); } );
    queue.Retire( 1, [ &destroyed ]() { destroyed.push_back( 1 ); } );
    queue.Retire( 3, [ &destroyed ]() { destroyed.push_back( 31 ); } );
    Expect( queue.PendingCount() == 3, "deferred deletion tracks pending callbacks" );

    queue.Collect( 0 );
    Expect( destroyed.empty(), "deferred deletion keeps resources before completion" );
    queue.Collect( 1 );
    Expect( destroyed == std::vector< int >{ 1 }, "deferred deletion collects the completed prefix" );
    queue.Collect( 3 );
    Expect( destroyed == std::vector< int >( { 1, 30, 31 } ), "deferred deletion preserves equal-value order" );
    Expect( queue.PendingCount() == 0, "deferred deletion queue drains completed callbacks" );

    queue.Retire( 99, [ &destroyed ]() { destroyed.push_back( 99 ); } );
    queue.Flush();
    Expect( destroyed.back() == 99 && queue.PendingCount() == 0, "deferred deletion flush handles shutdown" );
}

void TestStagingRingAllocator() {
    Vk_StagingRingAllocator ring;
    ring.Init( 32 );

    Vk_StagingReservation first{};
    Vk_StagingReservation second{};
    Vk_StagingReservation wrapped{};
    Expect( ring.TryReserve( 12, 4, first ) && first.myOffset == 0, "staging ring: first reservation" );
    Expect( ring.TryReserve( 12, 4, second ) && second.myOffset == 12, "staging ring: second reservation" );
    ring.Commit( first, 1 );
    ring.Commit( second, 2 );

    ring.Collect( 1 );
    Expect( ring.PendingCount() == 1 && ring.UsedBytes() == 12, "staging ring: completion value reclaims oldest range" );
    Expect( ring.TryReserve( 12, 4, wrapped ) && wrapped.myOffset == 0, "staging ring: allocation wraps without straddling buffer end" );
    ring.Commit( wrapped, 3 );
    Expect( ring.PeakUsedBytes() == 32, "staging ring: wrap padding contributes to capacity" );

    ring.Collect( 3 );
    Expect( ring.PendingCount() == 0 && ring.UsedBytes() == 0, "staging ring: completed ranges fully reclaimed" );

    Vk_StagingReservation tooLarge{};
    Expect( !ring.TryReserve( 33, 4, tooLarge ), "staging ring: oversized upload rejected" );
}

void TestWorkerPool() {
    Util_WorkerPool workers( 2 );
    auto            value   = workers.Enqueue( []() { return 42; } );
    auto            failing = workers.Enqueue( []() -> int { throw std::runtime_error( "worker failure" ); } );
    Expect( value.get() == 42, "worker pool: result crosses CPU queue" );

    bool propagated = false;
    try {
        ( void )failing.get();
    }
    catch ( const std::runtime_error& ) {
        propagated = true;
    }
    Expect( propagated, "worker pool: decode exceptions propagate to render-thread consumer" );
}

void TestRhiOpaqueDeviceAndCommandList() {
    // Gfx-facing path: only Rhi/ headers (vulkan included elsewhere in this TU for legacy Vk_RhiDevice test).
    Rhi_Device device = Rhi::DeviceCreateHeadless( false );
    Expect( static_cast< bool >( device ), "Rhi DeviceCreateHeadless returns handle" );
    Expect( Rhi::DeviceIsValid( device ), "Rhi DeviceIsValid after headless create" );
    Expect( !Rhi::DeviceHasLogicalDevice( device ), "Headless Rhi device has no logical device" );
    Expect( !Rhi::DeviceSupportsDrawIndexedIndirectCount( device ), "Headless Rhi device has no indirect-count support" );

    Rhi_CommandList list = Rhi::DeviceCreateCommandList( device );
    Expect( static_cast< bool >( list ), "Rhi DeviceCreateCommandList returns handle" );
    Expect( Rhi::CommandListIsValid( list ), "Rhi CommandListIsValid" );
    Expect( !Rhi::CommandListIsRecordingReady( list ), "CommandList not recording-ready until backend bind" );

    // Destroy device while a command list still lives — shell stays until list is destroyed (refcount).
    Rhi::DeviceDestroy( device );
    Expect( !static_cast< bool >( device ), "DeviceDestroy clears handle" );
    Expect( Rhi::CommandListIsValid( list ), "CommandList remains valid after DeviceDestroy (refcount)" );

    Rhi::CommandListBeginDebugLabel( list, "GfxTests.Rhi" );
    Rhi::CommandListEndDebugLabel( list );

    Rhi::CommandListDestroy( list );
    Expect( !static_cast< bool >( list ), "CommandListDestroy clears handle" );

    // Resource create without logical device must fail closed.
    Rhi_Device      again = Rhi::DeviceCreateHeadless( false );
    Rhi::BufferDesc bufDesc{};
    bufDesc.mySizeBytes = 64;
    Rhi_Buffer buf      = Rhi::DeviceCreateBuffer( again, bufDesc );
    Expect( !static_cast< bool >( buf ), "CreateBuffer fails closed without logical device" );
    Rhi::DeviceDestroy( again );
}

void TestRhiComputeCreateSurface() {
    Rhi_Device device = Rhi::DeviceCreateHeadless( false );
    Expect( static_cast< bool >( device ), "Rhi compute surface: headless device" );
    Expect( !Rhi::DeviceHasLogicalDevice( device ), "Rhi compute surface: no logical device" );

    Rhi::SamplerDesc samplerDesc{};
    Expect( !static_cast< bool >( Rhi::DeviceCreateSampler( device, samplerDesc ) ), "CreateSampler fails closed without logical device" );

    Rhi::DescriptorSetLayoutBinding binding{};
    binding.myBinding = 0;
    binding.myType    = Rhi_DescriptorType::StorageImage;
    binding.myStages  = Rhi_ShaderStage::Compute;
    Rhi::DescriptorSetLayoutDesc layoutDesc{};
    layoutDesc.myBindings     = &binding;
    layoutDesc.myBindingCount = 1;
    Expect( !static_cast< bool >( Rhi::DeviceCreateDescriptorSetLayout( device, layoutDesc ) ), "CreateDescriptorSetLayout fails closed" );

    Rhi::DescriptorPoolSize poolSize{ Rhi_DescriptorType::StorageImage, 1 };
    Rhi::DescriptorPoolDesc poolDesc{};
    poolDesc.myMaxSets       = 1;
    poolDesc.myPoolSizes     = &poolSize;
    poolDesc.myPoolSizeCount = 1;
    Expect( !static_cast< bool >( Rhi::DeviceCreateDescriptorPool( device, poolDesc ) ), "CreateDescriptorPool fails closed" );

    Rhi::PipelineLayoutDesc pipeLayoutDesc{};
    Expect( !static_cast< bool >( Rhi::DeviceCreatePipelineLayout( device, pipeLayoutDesc ) ), "CreatePipelineLayout fails closed" );

    Rhi::ComputePipelineDesc pipeDesc{};
    Expect( !static_cast< bool >( Rhi::DeviceCreateComputePipeline( device, pipeDesc ) ), "CreateComputePipeline fails closed" );

    Rhi::DescriptorBufferWrite bufWrite{};
    Rhi::DeviceUpdateDescriptorBuffers( device, &bufWrite, 1 );

    Expect( Rhi::DeviceMapBuffer( device, {} ) == nullptr, "DeviceMapBuffer fails closed without logical device" );

    Expect( static_cast< uint32_t >( Rhi_DescriptorType::StorageImage ) != 0 || true, "DescriptorType enum available" );
    Expect( Rhi_ImageLayout::DepthStencilReadOnly != Rhi_ImageLayout::ShaderReadOnly, "DepthStencilReadOnly distinct from ShaderReadOnly" );

    Rhi::DeviceDestroy( device );
}

void TestRhiGraphicsCreateSurface() {
    Rhi_Device device = Rhi::DeviceCreateHeadless( false );
    Expect( static_cast< bool >( device ), "Rhi graphics surface: headless device" );
    Expect( !Rhi::DeviceHasLogicalDevice( device ), "Rhi graphics surface: no logical device" );

    Rhi::AttachmentDesc colorAtt{};
    colorAtt.myFormat            = Rhi_Format::RGBA16_Sfloat;
    colorAtt.myFinalLayout       = Rhi_ImageLayout::ShaderReadOnly;
    const uint32_t      colorIdx = 0;
    Rhi::RenderPassDesc rpDesc{};
    rpDesc.myAttachments            = &colorAtt;
    rpDesc.myAttachmentCount        = 1;
    rpDesc.myColorAttachmentIndices = &colorIdx;
    rpDesc.myColorAttachmentCount   = 1;
    Expect( !static_cast< bool >( Rhi::DeviceCreateRenderPass( device, rpDesc ) ), "CreateRenderPass fails closed" );

    Rhi::FramebufferDesc fbDesc{};
    Expect( !static_cast< bool >( Rhi::DeviceCreateFramebuffer( device, fbDesc ) ), "CreateFramebuffer fails closed" );

    Rhi::GraphicsPipelineDesc gfxDesc{};
    Expect( !static_cast< bool >( Rhi::DeviceCreateGraphicsPipeline( device, gfxDesc ) ), "CreateGraphicsPipeline fails closed" );

    Expect( Rhi_CullMode::None != Rhi_CullMode::Back, "CullMode enum available" );
    Expect( Rhi_AttachmentLoadOp::Clear != Rhi_AttachmentLoadOp::Load, "AttachmentLoadOp enum available" );

    Rhi::DeviceDestroy( device );
}

void TestRhiGraphicsRecordingSurface() {
    // E4.6a: graphics recording APIs must compile and no-op safely without a bound Vk command buffer.
    Rhi_Device      device = Rhi::DeviceCreateHeadless( false );
    Rhi_CommandList list   = Rhi::DeviceCreateCommandList( device );

    // Adopts register non-owned table records on the device (FND-A1); fake pointer values are
    // safe here because nothing destroys the underlying "native" handles.
    Rhi_RenderPass  rp = RhiVulkan::RenderPassAdopt( device, reinterpret_cast< VkRenderPass >( static_cast< uintptr_t >( 0x11 ) ) );
    Rhi_Framebuffer fb = RhiVulkan::FramebufferAdopt( device, reinterpret_cast< VkFramebuffer >( static_cast< uintptr_t >( 0x22 ) ) );
    Expect( static_cast< bool >( rp ), "RenderPassAdopt yields handle" );
    Expect( static_cast< bool >( fb ), "FramebufferAdopt yields handle" );
    Expect( RhiVulkan::RenderPassGetVk( device, rp ) == reinterpret_cast< VkRenderPass >( static_cast< uintptr_t >( 0x11 ) ), "RenderPassGetVk table round-trip" );
    Expect( RhiVulkan::FramebufferGetVk( device, fb ) == reinterpret_cast< VkFramebuffer >( static_cast< uintptr_t >( 0x22 ) ), "FramebufferGetVk table round-trip" );

    const Rhi::ClearValue depthClear = Rhi::MakeClearDepthStencil( 0.0f );

    Rhi::RenderPassBeginInfo begin{};
    begin.myRenderPass  = rp;
    begin.myFramebuffer = fb;
    begin.myWidth       = 64;
    begin.myHeight      = 64;
    begin.myClears      = &depthClear;
    begin.myClearCount  = 1;
    Rhi::CommandListBeginRenderPass( list, begin );
    Rhi::CommandListSetViewport( list, Rhi::Viewport{ 0.f, 0.f, 64.f, 64.f, 0.f, 1.f } );
    Rhi::CommandListSetScissor( list, Rhi::Scissor{ 0, 0, 64, 64 } );
    Rhi::CommandListSetDepthBias( list, 1.0f, 0.0f, 1.5f );

    const std::array< Rhi::ClearAttachment, 2 > clearAttachments = {
        Rhi::ClearAttachment{ Rhi::MakeClearColor( 0.05f, 0.05f, 0.08f, 1.0f ), 0 },
        Rhi::ClearAttachment{ Rhi::MakeClearDepthStencil( 1.0f ), 0 },
    };
    const Rhi::ClearRect clearRect{ 0, 0, 64, 64, 0, 1 };
    Rhi::CommandListClearAttachments( list, clearAttachments.data(), static_cast< uint32_t >( clearAttachments.size() ), &clearRect, 1 );

    const uint32_t dynOffset = 256u;
    Rhi::CommandListBindDescriptorSet( list, Rhi_PipelineBindPoint::Graphics, {}, 0, {}, &dynOffset, 1 );
    Rhi_Buffer      vb = RhiVulkan::BufferAdopt( device, reinterpret_cast< VkBuffer >( static_cast< uintptr_t >( 0x33 ) ) );
    Rhi_Buffer      ib = RhiVulkan::BufferAdopt( device, reinterpret_cast< VkBuffer >( static_cast< uintptr_t >( 0x44 ) ) );
    Rhi::BufferCopy copy{};
    copy.mySrc       = vb;
    copy.myDst       = ib;
    copy.mySizeBytes = 64;
    Rhi::CommandListFillBuffer( list, vb, 0, 64, 0 );
    Rhi::CommandListCopyBuffer( list, copy );
    Rhi::CommandListBindVertexBuffer( list, 0, vb, 0 );
    Rhi::CommandListBindIndexBuffer( list, ib, 0, Rhi_IndexType::Uint32 );
    Rhi::CommandListDraw( list, 3, 1, 0, 0 );
    Rhi::CommandListDrawIndexed( list, 3, 1, 0, 0, 0 );
    Rhi::CommandListDrawIndexedIndirect( list, ib, 0, 1, 20 );
    Rhi::CommandListDrawIndexedIndirectCount( list, ib, 0, vb, 0, 1, 20 );
    Rhi::CommandListEndRenderPass( list );

    Rhi::MemoryBarrierDesc mem{};
    mem.mySrcStage  = Rhi_PipelineStage::ComputeShader;
    mem.myDstStage  = Rhi_PipelineStage::ComputeShader;
    mem.mySrcAccess = Rhi_Access::ShaderWrite;
    mem.myDstAccess = Rhi_Access::ShaderRead;
    Rhi::CommandListMemoryBarrier( list, mem );

    const Rhi_PipelineStage depthStages = Rhi_PipelineStage::EarlyFragmentTests | Rhi_PipelineStage::LateFragmentTests;
    Expect( ( static_cast< uint32_t >( depthStages ) & static_cast< uint32_t >( Rhi_PipelineStage::EarlyFragmentTests ) ) != 0, "EarlyFragmentTests flag set" );
    Expect( ( static_cast< uint32_t >( depthStages ) & static_cast< uint32_t >( Rhi_PipelineStage::LateFragmentTests ) ) != 0, "LateFragmentTests flag set" );
    const Rhi_Access indirectRead = Rhi_Access::IndirectCommandRead | Rhi_Access::VertexAttributeRead;
    Expect( ( static_cast< uint32_t >( indirectRead ) & static_cast< uint32_t >( Rhi_Access::IndirectCommandRead ) ) != 0, "IndirectCommandRead flag set" );
    const Rhi_PipelineStage compactToIndirectStages = Rhi_PipelineStage::ComputeShader | Rhi_PipelineStage::DrawIndirect;
    const Rhi_Access        compactToIndirectAccess = Rhi_Access::ShaderWrite | Rhi_Access::IndirectCommandRead;
    Expect( ( static_cast< uint32_t >( compactToIndirectStages ) & static_cast< uint32_t >( Rhi_PipelineStage::DrawIndirect ) ) != 0, "DrawIndirect stage flag set" );
    Expect( ( static_cast< uint32_t >( compactToIndirectAccess ) & static_cast< uint32_t >( Rhi_Access::ShaderWrite ) ) != 0,
            "Compute write access flag set for indirect compact" );
    Expect( ( static_cast< uint32_t >( static_cast< Rhi_BufferUsage >( Rhi_BufferUsage::Storage | Rhi_BufferUsage::Indirect ) )
              & static_cast< uint32_t >( Rhi_BufferUsage::Indirect ) )
                != 0,
            "Indirect buffer usage flag set" );

    // Adopted handles: erase-only destroys (non-owned, so no native vkDestroy happens).
    Rhi::DeviceDestroyBuffer( device, vb );
    Rhi::DeviceDestroyBuffer( device, ib );
    Rhi::DeviceDestroyRenderPass( device, rp );
    Rhi::DeviceDestroyFramebuffer( device, fb );

    Rhi::CommandListDestroy( list );
    Rhi::DeviceDestroy( device );
}

void TestRhiStaleHandleFailsClosed() {
    // FND-A1: stale or foreign ids must fail closed — resolve to null, destroy is a no-op
    // (with a one-shot error log by design). No pointer reinterpretation anywhere.
    Rhi_Device device = Rhi::DeviceCreateHeadless( false );

    Rhi_Buffer buf = RhiVulkan::BufferAdopt( device, reinterpret_cast< VkBuffer >( static_cast< uintptr_t >( 0x55 ) ) );
    Expect( static_cast< bool >( buf ), "BufferAdopt registers a table record" );
    Expect( RhiVulkan::BufferGetVk( device, buf ) == reinterpret_cast< VkBuffer >( static_cast< uintptr_t >( 0x55 ) ), "BufferGetVk resolves adopted record" );

    Rhi_Buffer stale = buf;  // handles are value types; copy keeps the id alive after destroy
    Rhi::DeviceDestroyBuffer( device, buf );
    Expect( !static_cast< bool >( buf ), "DeviceDestroyBuffer clears the live handle" );

    Expect( RhiVulkan::BufferGetVk( device, stale ) == VK_NULL_HANDLE, "Stale buffer id resolves to null (fail closed)" );
    Rhi::DeviceDestroyBuffer( device, stale );  // one-shot log; must not crash
    Expect( !static_cast< bool >( stale ), "Stale destroy nulls the handle" );

    Rhi_RenderPass foreign{};
    foreign.myId = 0xDEAD;  // never registered on this device
    Expect( RhiVulkan::RenderPassGetVk( device, foreign ) == VK_NULL_HANDLE, "Foreign render-pass id resolves to null" );
    Rhi::DeviceDestroyRenderPass( device, foreign );
    Expect( !static_cast< bool >( foreign ), "Foreign destroy nulls the handle" );

    // Double-adopt of the same native handle returns distinct table ids (documented no-dedupe).
    Rhi_Sampler sa = RhiVulkan::SamplerAdopt( device, reinterpret_cast< VkSampler >( static_cast< uintptr_t >( 0x66 ) ) );
    Rhi_Sampler sb = RhiVulkan::SamplerAdopt( device, reinterpret_cast< VkSampler >( static_cast< uintptr_t >( 0x66 ) ) );
    Expect( sa.myId != sb.myId, "Double-adopt yields distinct ids" );
    Rhi::DeviceDestroySampler( device, sa );
    Rhi::DeviceDestroySampler( device, sb );

    Rhi::DeviceDestroy( device );
}

void TestDdgiWorldBvh() {
    Gfx_MeshCpu mesh;
    for ( auto p : { glm::vec3( -1, -1, 0 ), glm::vec3( 1, -1, 0 ), glm::vec3( 0, 1, 0 ) } ) {
        Gfx_Vertex v{};
        v.pos      = p;
        v.texCoord = glm::vec2( .25f, .75f );
        mesh.myVertices.push_back( v );
    }
    mesh.myIndices = { 0, 1, 2 };
    Gfx_DdgiScene world;
    float         distance = 0;
    uint32_t      material = UINT32_MAX;
    Expect( !world.Trace( { 0, 0, 2 }, { 0, 0, -1 }, 10, distance, material ), "Empty DDGI BVH misses" );
    // Exercise several internal nodes, nearest-hit pruning, nonuniform/mirrored transforms.
    for ( uint32_t i = 0; i < 40; i++ ) {
        auto transform = glm::translate( glm::mat4( 1 ), glm::vec3( float( i % 5 ) * 4, float( i / 5 ) * 4, float( i ) * .1f ) );
        transform      = glm::scale( transform, glm::vec3( i % 2 ? -2.f : 2.f, 1.f, 1.f ) );
        world.AddMesh( mesh, transform, i );
    }
    world.AddMesh( mesh, glm::translate( glm::mat4( 1 ), glm::vec3( 0, 0, 1 ) ), 99 );
    world.Build();
    Expect( world.myNodes.size() > 1, "DDGI BVH contains internal nodes" );
    Expect( world.Trace( { 0, 0, 2 }, { 0, 0, -1 }, 10, distance, material ) && material == 99 && std::abs( distance - 1 ) < 1e-5f,
            "DDGI world BVH chooses nearest transformed surface" );
    Expect( !world.Trace( { -4, 0, 2 }, { 0, 0, -1 }, 10, distance, material ), "DDGI parallel slab outside bounds misses" );
    Expect( !world.Trace( { 0, 0, 2 }, { 0, 0, -1 }, .5f, distance, material ), "DDGI ray maximum distance excludes distant geometry" );
    // Compare against independent brute-force triangle intersection over many oblique rays.
    for ( uint32_t k = 0; k < 160; k++ ) {
        glm::vec3 o( float( k % 20 ) - 2, float( k / 20 ) * 4, 8 );
        glm::vec3 d        = glm::normalize( glm::vec3( .07f * float( int( k % 7 ) - 3 ), -.09f * float( int( k % 5 ) - 2 ), -1 ) );
        float     nearest  = 50;
        uint32_t  expected = UINT32_MAX;
        for ( size_t i = 0; i < world.myTriangles.size(); i++ ) {
            const auto& t = world.myTriangles[ i ];
            glm::vec3   a = t.myPosition, b = a + glm::vec3( t.myEdge1 ), c = a + glm::vec3( t.myEdge2 );
            glm::vec3   normal      = glm::cross( b - a, c - a );
            float       denominator = glm::dot( normal, d );
            if ( std::abs( denominator ) < 1e-8f )
                continue;
            float     z     = glm::dot( normal, a - o ) / denominator;
            glm::vec3 point = o + d * z;
            if ( z > 1e-4f && z < nearest && glm::dot( glm::cross( b - a, point - a ), normal ) >= -1e-6f && glm::dot( glm::cross( c - b, point - b ), normal ) >= -1e-6f
                 && glm::dot( glm::cross( a - c, point - c ), normal ) >= -1e-6f ) {
                nearest  = z;
                expected = world.myMaterialIds[ i ];
            }
        }
        bool hit = world.Trace( o, d, 50, distance, material );
        Expect( hit == ( expected != UINT32_MAX ) && std::abs( nearest - distance ) < 1e-4f && ( !hit || material == expected ),
                "DDGI BVH agrees with brute-force ray intersection" );
    }
}

}  // namespace

int main() {
    const auto repoRoot = FindRepoRootFromExe();
    if ( repoRoot.empty() ) {
        std::cerr << "GfxTests: cannot find repo root (VulkanDesktop.sln)\n";
        return 1;
    }

    Util_EngineConfig config;
    try {
        InitTestConfig( repoRoot, config );
    }
    catch ( const std::exception& e ) {
        std::cerr << "GfxTests init failed: " << e.what() << '\n';
        return 1;
    }

    TestConfigPrecedence( repoRoot );
    TestSliceSceneAssets( repoRoot );
    TestSoAGeneration();
    TestTransparentSortStableUnderRotation();
    TestDirectionalLightViewOrientation();
    TestVulkanViewportClipZContract();
    TestDirectionalShadowSetupForSmallScene();
    TestSunElevationShadowGate();
    TestShadowObjectDataContract();
    TestCsmSetup();
    TestCsmWorldGridStability();
    TestDdgiWorldBvh();
    TestEntityGpuRecordSync();
    TestEntityIndirectSlot();
    TestCpuGpuCullParityDemoViews();
    TestCpuGpuCullParityLayerMask();
    TestLodGpuEntityRecordParity();
    TestClusterIndexFromTile();
    TestClusterGridCount();
    TestRenderPresetHybridDeferred();
    TestHybridDeferredFramePlan();
    TestResolveEnableFlagsFromBuildInput();
    TestTemporalHaltonJitter();
    TestRhiVulkanConversions();
    TestVulkanCapabilityTiers();
    TestDeferredDeletionQueue();
    TestStagingRingAllocator();
    TestWorkerPool();
    TestRhiDeviceHeadlessConstruct();
    TestRhiOpaqueDeviceAndCommandList();
    TestRhiComputeCreateSurface();
    TestRhiGraphicsCreateSurface();
    TestRhiGraphicsRecordingSurface();
    TestRhiStaleHandleFailsClosed();
    TestGpuCullSkipsCpuFrustumCull();
    TestDemoCullAndBatch();

    // Gpu_MaterialTableEntry std430 layout: static_assert in Vk_Types.h (VulkanDesktop build). Shader: VK_MAX_BINDLESS_TEXTURES.
    Expect( VkDescriptorPolicy::kMaxBindlessTextures == 1024, "kMaxBindlessTextures must match TriangleFrag_Lit_Bindless.frag VK_MAX_BINDLESS_TEXTURES" );

    if ( gFailures > 0 ) {
        std::cerr << "GfxTests: " << gFailures << " failure(s)\n";
        return 1;
    }

    std::cout << "GfxTests: all passed\n";
    return 0;
}

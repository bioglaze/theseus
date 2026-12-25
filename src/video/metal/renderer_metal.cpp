#include <Foundation/Foundation.hpp>
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>
#include "buffer.h"
#include "camera.h"
#include "material.h"
#include "matrix.h"
#include "mesh.h"
#include "renderer.h"
#include "shader.h"
#include "texture.h"
#include "te_stdlib.h"
#include "vec3.h"

void InitLightTiler( unsigned widthPixels, unsigned heightPixels );
teBuffer CreateBuffer( MTL::Device* device, unsigned dataBytes, bool isStaging, const char* debugName );
MTL::Buffer* BufferGetBuffer( const teBuffer& buffer );
MTL::Function* teShaderGetVertexProgram( const teShader& shader );
MTL::Function* teShaderGetPixelProgram( const teShader& shader );
MTL::Texture* TextureGetMetalTexture( unsigned index );
teTextureCube teCreateTextureCube( unsigned dimension, unsigned flags );
unsigned GetMaxLightsPerTile( unsigned height );
unsigned GetPointLightCount();
unsigned GetSpotLightCount();
teBuffer GetPointLightCenterAndRadiusBuffer();
teBuffer GetPointLightColorBuffer();
teBuffer GetSpotLightCenterAndRadiusBuffer();
teBuffer GetSpotLightParamBuffer();
teBuffer GetSpotLightColorBuffer();
teBuffer GetLightIndexBuffer();
void WaitForPreviousFrame();
void AddCompletedHandler();

static const unsigned MaxPSOs = 250;
static constexpr unsigned UiBufferBytes = 1024 * 1024 * 8;
const unsigned MaxFramesInFlight = 3;

extern float gFrameGpuTimeMs;

// Must match shader header ubo.h
struct PerObjectUboStruct
{
    Matrix   localToClip;
    Matrix   localToView;
    Matrix   localToShadowClip;
    Matrix   localToWorld;
    Matrix   clipToView;
    Matrix   worldToView;
    Vec4     bloomParams;
    Vec4     tilesXY;
    Vec4     tint{ 1, 1, 1, 1  };
    Vec4     lightDir;
    Vec4     lightColor;
    Vec4     lightPosition;
    unsigned pointLightCount{ 0 };
    unsigned spotLightCount{ 0 };
    unsigned maxLightsPerTile{ 0 };
    unsigned shadowDim{ 0 };
};

constexpr unsigned UniformBufferSize = sizeof( PerObjectUboStruct ) * 10000;

struct FrameResource
{
    MTL::CommandBuffer* commandBuffer = nullptr;
    MTL::Buffer*        uniformBuffer = nullptr;
    unsigned            uboOffset = 0;
};

struct PSO
{
    MTL::RenderPipelineState* pso = nullptr;
    MTL::Function*            vertexFunction = nullptr;
    MTL::Function*            pixelFunction = nullptr;
    MTL::PixelFormat          colorFormat = MTL::PixelFormatBGRA8Unorm_sRGB;
    MTL::PixelFormat          depthFormat = MTL::PixelFormatDepth32Float;
    teBlendMode               blendMode = teBlendMode::Off;
    teTopology                topology = teTopology::Triangles;
    bool                      isUI = false;
};

struct Renderer
{
    MTL::RenderCommandEncoder* renderEncoder;
    MTL::CommandQueue*         commandQueue;
    MTL::RenderPassDescriptor* renderPassDescriptorFBO;
    FrameResource              frameResources[ MaxFramesInFlight ];
    teTextureFormat            colorFormat = teTextureFormat::BGRA_sRGB;
    PSO psos[ MaxPSOs ];
    
    MTL::DepthStencilState* depthStateGreaterWriteOn;
    MTL::DepthStencilState* depthStateGreaterWriteOff;
    MTL::DepthStencilState* depthStateNoneWriteOff;
    MTL::DepthStencilState* depthStateLessEqualWriteOn;
    MTL::DepthStencilState* depthStateLessEqualWriteOff;

    MTL::SamplerState* anisotropicRepeat;
    MTL::SamplerState* anisotropicClamp;
    MTL::SamplerState* linearRepeat;
    MTL::SamplerState* linearClamp;
    MTL::SamplerState* nearestRepeat;
    MTL::SamplerState* nearestClamp;

    unsigned indexCounter = 0;
    unsigned uvCounter = 0;
    unsigned positionCounter = 0;
    unsigned normalCounter = 0;
    unsigned tangentCounter = 0;

    unsigned width = 0;
    unsigned height = 0;
    
    teBuffer staticMeshIndexBuffer;
    teBuffer staticMeshIndexStagingBuffer;
    teBuffer staticMeshPositionBuffer;
    teBuffer staticMeshPositionStagingBuffer;
    teBuffer staticMeshUVStagingBuffer;
    teBuffer staticMeshUVBuffer;
    teBuffer staticMeshNormalBuffer;
    teBuffer staticMeshNormalStagingBuffer;
    teBuffer staticMeshTangentBuffer;
    teBuffer staticMeshTangentStagingBuffer;

    teBuffer    uiVertexBuffer;
    teBuffer    uiIndexBuffer;

    teTexture2D defaultTexture2D;
    teTextureCube defaultTextureCube;
    teShader lineShader;
    teBuffer lineVertexBuffer;
    unsigned lineCount = 0;

    MTL::PixelFormat currentColorFormat;
    bool isRenderingToTexture = false;
    unsigned frameIndex = 0;
    NS::AutoreleasePool* autoReleasePool = nullptr;

    unsigned statDrawCalls = 0;
    unsigned statPSOBinds = 0;
};

Renderer renderer;

MTL::Library* shaderLibrary;
CA::MetalDrawable* gDrawable;
extern CA::MetalLayer* gMetalLayer;
extern MTL::Device* gDevice;
MTL::CommandQueue* gCommandQueue;
MTL::RenderPassDescriptor* renderPassDescriptor;
MTL::CommandBuffer* gCommandBuffer;

double GetMilliseconds()
{
    return CFAbsoluteTimeGetCurrent() * 1000;
}

teTexture2D GetDefaultTexture2D()
{
    return renderer.defaultTexture2D;
}

teTextureCube GetDefaultTextureCube()
{
    return renderer.defaultTextureCube;
}

MTL::Buffer* GetUniformBufferAndOffset( unsigned& outOffset )
{
    outOffset = renderer.frameResources[ renderer.frameIndex ].uboOffset;
    
    return renderer.frameResources[ renderer.frameIndex ].uniformBuffer;
}

static MTL::SamplerState* GetSampler( teTextureSampler sampler )
{
    if (sampler == teTextureSampler::LinearClamp) return renderer.linearClamp;
    if (sampler == teTextureSampler::LinearRepeat) return renderer.linearRepeat;
    if (sampler == teTextureSampler::NearestClamp) return renderer.nearestClamp;
    if (sampler == teTextureSampler::NearestRepeat) return renderer.nearestRepeat;
    if (sampler == teTextureSampler::Anisotropic8Clamp) return renderer.anisotropicClamp;
    if (sampler == teTextureSampler::Anisotropic8Repeat) return renderer.anisotropicRepeat;

    teAssert( !"Unhandled sampler!" );
    return renderer.linearClamp;
}

void RendererGetSize( unsigned& outWidth, unsigned& outHeight )
{
    outWidth = renderer.width;
    outHeight = renderer.height;
}

void teLoadMetalShaderLibrary()
{
    NS::Error* error = nullptr;
    shaderLibrary = gDevice->newLibrary( NS::String::string( "shaders.metallib", NS::UTF8StringEncoding ), &error );

    if (!shaderLibrary)
    {
        tePrint( "Failed to load (shaders.metallib) library. error ===== %s\n", error ? error->localizedDescription()->utf8String() : "<null>" );
    }
}

void WaitPreviousFence()
{
    // Only used in Vulkan
}

teBuffer CreateBuffer( unsigned size, const char* debugName )
{
    return CreateBuffer( gDevice, size, false, debugName );
}

teBuffer CreateStagingBuffer( unsigned size, const char* debugName )
{
    return CreateBuffer( gDevice, size, true, debugName );
}

void teCreateRenderer( unsigned swapInterval, unsigned width, unsigned height )
{
    MTL::SamplerDescriptor* samplerDescriptor = MTL::SamplerDescriptor::alloc()->init();

    samplerDescriptor->setMinFilter( MTL::SamplerMinMagFilterLinear );
    samplerDescriptor->setMagFilter( MTL::SamplerMinMagFilterLinear );
    samplerDescriptor->setMipFilter( MTL::SamplerMipFilterLinear );
    samplerDescriptor->setSAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setTAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setRAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setMaxAnisotropy( 1 );
    samplerDescriptor->setLabel( NS::String::string( "linearRepeat", NS::UTF8StringEncoding ) );
    renderer.linearRepeat = gDevice->newSamplerState( samplerDescriptor );

    samplerDescriptor->setMinFilter( MTL::SamplerMinMagFilterLinear );
    samplerDescriptor->setMagFilter( MTL::SamplerMinMagFilterLinear );
    samplerDescriptor->setMipFilter( MTL::SamplerMipFilterLinear );
    samplerDescriptor->setSAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setTAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setRAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setMaxAnisotropy( 1 );
    samplerDescriptor->setLabel( NS::String::string( "linearClamp", NS::UTF8StringEncoding ) );
    renderer.linearClamp = gDevice->newSamplerState( samplerDescriptor );

    samplerDescriptor->setMinFilter( MTL::SamplerMinMagFilterLinear );
    samplerDescriptor->setMagFilter( MTL::SamplerMinMagFilterLinear );
    samplerDescriptor->setMipFilter( MTL::SamplerMipFilterLinear );
    samplerDescriptor->setSAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setTAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setRAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setMaxAnisotropy( 8 );
    samplerDescriptor->setLabel( NS::String::string( "anisotropicRepeat", NS::UTF8StringEncoding ) );
    renderer.anisotropicRepeat = gDevice->newSamplerState( samplerDescriptor );

    samplerDescriptor->setMinFilter( MTL::SamplerMinMagFilterLinear );
    samplerDescriptor->setMagFilter( MTL::SamplerMinMagFilterLinear );
    samplerDescriptor->setMipFilter( MTL::SamplerMipFilterLinear );
    samplerDescriptor->setSAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setTAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setRAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setMaxAnisotropy( 8 );
    samplerDescriptor->setLabel( NS::String::string( "anisotropicClamp", NS::UTF8StringEncoding ) );
    renderer.anisotropicClamp = gDevice->newSamplerState( samplerDescriptor );

    samplerDescriptor->setMinFilter( MTL::SamplerMinMagFilterNearest );
    samplerDescriptor->setMagFilter( MTL::SamplerMinMagFilterNearest );
    samplerDescriptor->setMipFilter( MTL::SamplerMipFilterNearest );
    samplerDescriptor->setSAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setTAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setRAddressMode( MTL::SamplerAddressModeRepeat );
    samplerDescriptor->setMaxAnisotropy( 1 );
    samplerDescriptor->setLabel( NS::String::string( "nearestRepeat", NS::UTF8StringEncoding ) );
    renderer.nearestRepeat = gDevice->newSamplerState( samplerDescriptor );

    samplerDescriptor->setMinFilter( MTL::SamplerMinMagFilterNearest );
    samplerDescriptor->setMagFilter( MTL::SamplerMinMagFilterNearest );
    samplerDescriptor->setMipFilter( MTL::SamplerMipFilterNearest );
    samplerDescriptor->setSAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setTAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setRAddressMode( MTL::SamplerAddressModeClampToEdge );
    samplerDescriptor->setMaxAnisotropy( 1 );
    samplerDescriptor->setLabel( NS::String::string( "nearestClamp", NS::UTF8StringEncoding ) );
    renderer.nearestClamp = gDevice->newSamplerState( samplerDescriptor );

    MTL::DepthStencilDescriptor* depthStateDesc = MTL::DepthStencilDescriptor::alloc()->init();
    depthStateDesc->setDepthCompareFunction( MTL::CompareFunctionGreater );
    depthStateDesc->setDepthWriteEnabled( true );
    depthStateDesc->setLabel( NS::String::string( "depthStateGreaterWriteOn", NS::UTF8StringEncoding ) );
    renderer.depthStateGreaterWriteOn = gDevice->newDepthStencilState( depthStateDesc );
    
    depthStateDesc->setDepthCompareFunction( MTL::CompareFunctionGreater );
    depthStateDesc->setDepthWriteEnabled( false );
    depthStateDesc->setLabel( NS::String::string( "depthStateGreaterWriteOff", NS::UTF8StringEncoding ) );
    renderer.depthStateGreaterWriteOff = gDevice->newDepthStencilState( depthStateDesc );
    
    depthStateDesc->setDepthCompareFunction( MTL::CompareFunctionAlways );
    depthStateDesc->setDepthWriteEnabled( false );
    depthStateDesc->setLabel( NS::String::string( "depthStateNoneWriteOff", NS::UTF8StringEncoding ) );
    renderer.depthStateNoneWriteOff = gDevice->newDepthStencilState( depthStateDesc );

    depthStateDesc->setDepthCompareFunction( MTL::CompareFunctionLessEqual );
    depthStateDesc->setDepthWriteEnabled( false );
    depthStateDesc->setLabel( NS::String::string( "depthStateLessEqualWriteOff", NS::UTF8StringEncoding ) );
    renderer.depthStateLessEqualWriteOff = gDevice->newDepthStencilState( depthStateDesc );

    depthStateDesc->setDepthCompareFunction( MTL::CompareFunctionLessEqual );
    depthStateDesc->setDepthWriteEnabled( true );
    depthStateDesc->setLabel( NS::String::string( "depthStateLessEqualWriteOn", NS::UTF8StringEncoding ) );
    renderer.depthStateLessEqualWriteOn = gDevice->newDepthStencilState( depthStateDesc );

    renderer.width = width;
    renderer.height = height;
    
    renderer.commandQueue = gDevice->newCommandQueue();
    gCommandQueue = renderer.commandQueue;
    renderPassDescriptor = MTL::RenderPassDescriptor::alloc()->init();
    renderer.renderPassDescriptorFBO = MTL::RenderPassDescriptor::alloc()->init();

    const unsigned bufferBytes = 1024 * 1024 * 250;
    
    renderer.staticMeshIndexBuffer = CreateBuffer( gDevice, bufferBytes, false, "staticMeshIndexBuffer" );
    renderer.staticMeshIndexStagingBuffer = CreateBuffer( gDevice, bufferBytes, true, "staticMeshIndexStagingBuffer" );
    renderer.staticMeshPositionBuffer = CreateBuffer( gDevice, bufferBytes, false, "staticMeshPositionBuffer" );
    renderer.staticMeshPositionStagingBuffer = CreateBuffer( gDevice, bufferBytes, true, "staticMeshPositionStagingBuffer" );
    renderer.staticMeshUVBuffer = CreateBuffer( gDevice, bufferBytes, false, "staticMeshUVBuffer" );
    renderer.staticMeshUVStagingBuffer = CreateBuffer( gDevice, bufferBytes, true, "staticMeshUVStagingBuffer" );
    renderer.staticMeshNormalBuffer = CreateBuffer( gDevice, bufferBytes, false, "staticMeshNormalBuffer" );
    renderer.staticMeshNormalStagingBuffer = CreateBuffer( gDevice, bufferBytes, true, "staticMeshNormalStagingBuffer" );
    renderer.staticMeshTangentBuffer = CreateBuffer( gDevice, bufferBytes, false, "staticMeshTangentBuffer" );
    renderer.staticMeshTangentStagingBuffer = CreateBuffer( gDevice, bufferBytes, true, "staticMeshTangentStagingBuffer" );
    
    renderer.uiVertexBuffer = CreateBuffer( gDevice, UiBufferBytes, true, "uiVertexBuffer" );
    renderer.uiIndexBuffer = CreateBuffer( gDevice, UiBufferBytes, true, "uiIndexBuffer" );

    renderer.lineVertexBuffer = CreateBuffer( gDevice, 1024 * 1024 * 4, true, "lineVertexBuffer" );
    
    for (unsigned i = 0; i < MaxFramesInFlight; ++i)
    {
        renderer.frameResources[ i ].uniformBuffer = gDevice->newBuffer( UniformBufferSize, MTL::ResourceStorageModeManaged );
        renderer.frameResources[ i ].uniformBuffer->setLabel( NS::String::string( "uniform buffer", NS::UTF8StringEncoding ) );
    }
    
    unsigned char pixels[ 32 * 32 * 4 ];
    for (unsigned i = 0; i < 32 * 32 * 4; ++i)
    {
        pixels[ i ] = 0xFF;
    }
    teFile nullFile;
    memcpy( nullFile.path, "defaultTexture2D", strlen( "defaultTexture2D" ) );
    renderer.defaultTexture2D = teLoadTexture( nullFile, 0, pixels, 32, 32, teTextureFormat::RGBA_sRGB );
    
    renderer.defaultTextureCube = teCreateTextureCube( 32, 0 );

    InitLightTiler( width, height );

    teLoadMetalShaderLibrary();
}

void PushGroupMarker( const char* name )
{
    renderer.renderEncoder->pushDebugGroup( NS::String::string( name, NS::UTF8StringEncoding ) );
}

void PopGroupMarker()
{
    renderer.renderEncoder->popDebugGroup();
}

void UpdateStagingBuffer( const teBuffer& buffer, const void* data, unsigned dataBytes, unsigned offset )
{
    //tePrint("dataBytes %u, offset %u, buffer.size: %u\n", dataBytes, offset, buffer.sizeBytes);
    teAssert( dataBytes + offset <= buffer.sizeBytes );

    const unsigned dataBytesNextMultipleOf4 = ((dataBytes + 3) / 4) * 4;
    
    uint8_t* bufferPointer = (uint8_t *)(BufferGetBuffer( buffer )->contents());

    teMemcpy( bufferPointer + offset, data, dataBytesNextMultipleOf4 );
}

unsigned AddIndices( const unsigned short* indices, unsigned bytes )
{
    if (indices)
    {
        UpdateStagingBuffer( renderer.staticMeshIndexStagingBuffer, indices, bytes, renderer.indexCounter );
    }

    renderer.indexCounter += bytes;
    return renderer.indexCounter - bytes;
}

unsigned AddUVs( const float* uvs, unsigned bytes )
{
    if (uvs)
    {
        UpdateStagingBuffer( renderer.staticMeshUVStagingBuffer, uvs, bytes, renderer.uvCounter );
    }

    renderer.uvCounter += bytes;
    return renderer.uvCounter - bytes;
}

unsigned AddPositions( const float* positions, unsigned bytes )
{
    if (positions)
    {
        UpdateStagingBuffer( renderer.staticMeshPositionStagingBuffer, positions, bytes, renderer.positionCounter );
    }

    renderer.positionCounter += bytes;
    return renderer.positionCounter - bytes;
}

unsigned AddNormals( const float* normals, unsigned bytes )
{
    if (normals)
    {
        UpdateStagingBuffer( renderer.staticMeshNormalStagingBuffer, normals, bytes, renderer.normalCounter );
    }

    renderer.normalCounter += bytes;
    return renderer.normalCounter - bytes;
}

unsigned AddTangents( const float* tangents, unsigned bytes )
{
    if (tangents)
    {
        UpdateStagingBuffer( renderer.staticMeshTangentStagingBuffer, tangents, bytes, renderer.tangentCounter );
    }

    renderer.tangentCounter += bytes;
    return renderer.tangentCounter - bytes;
}

void UpdateUBO( const float localToClip[ 16 ], const float localToShadowClip[ 16 ],
                const float localToWorld[ 16 ],
                const ShaderParams& shaderParams, const Vec4& lightDir, const Vec4& lightColor, const Vec4& lightPosition, unsigned shadowDim, const float worldToView[ 16 ] )
{
    PerObjectUboStruct uboStruct = {};
    uboStruct.localToClip.InitFrom( localToClip );
    uboStruct.localToView.InitFrom( shaderParams.localToView );
    uboStruct.localToShadowClip.InitFrom( localToShadowClip );
    uboStruct.localToWorld.InitFrom( localToWorld );
    uboStruct.clipToView.InitFrom( shaderParams.clipToView );
    uboStruct.worldToView.InitFrom( worldToView );
    uboStruct.bloomParams.w = shaderParams.bloomThreshold;
    uboStruct.tilesXY.x = shaderParams.tilesXY[ 0 ];
    uboStruct.tilesXY.y = shaderParams.tilesXY[ 1 ];
    uboStruct.tilesXY.z = shaderParams.tilesXY[ 2 ];
    uboStruct.tilesXY.w = shaderParams.tilesXY[ 3 ];
    uboStruct.lightDir = lightDir;
    uboStruct.lightColor = lightColor;
    uboStruct.lightPosition = lightPosition;
    uboStruct.lightPosition.w = 1;
    uboStruct.tint.x = shaderParams.tint[ 0 ];
    uboStruct.tint.y = shaderParams.tint[ 1 ];
    uboStruct.tint.z = shaderParams.tint[ 2 ];
    uboStruct.tint.w = shaderParams.tint[ 3 ];
    uboStruct.maxLightsPerTile = GetMaxLightsPerTile( renderer.height );
    uboStruct.pointLightCount = GetPointLightCount();
    uboStruct.spotLightCount = GetSpotLightCount();
    uboStruct.shadowDim = shadowDim;
    
    MTL::Buffer* uniformBuffer = renderer.frameResources[ renderer.frameIndex ].uniformBuffer;
    uint8_t* bufferPointer = (uint8_t*)(uniformBuffer->contents()) + renderer.frameResources[ renderer.frameIndex ].uboOffset;

    memcpy( bufferPointer, &uboStruct, sizeof( PerObjectUboStruct ) );
}

void teBeginFrame()
{
    teAssert( renderer.autoReleasePool == nullptr );
    renderer.autoReleasePool = NS::AutoreleasePool::alloc()->init();

    WaitForPreviousFrame();
    renderer.frameIndex = (renderer.frameIndex + 1) % MaxFramesInFlight;

    renderer.frameResources[ renderer.frameIndex ].commandBuffer = renderer.commandQueue->commandBuffer();
    renderer.frameResources[ renderer.frameIndex ].commandBuffer->setLabel( NS::String::string( "command buffer", NS::UTF8StringEncoding ) );
    renderer.frameResources[ renderer.frameIndex ].uboOffset = 0;

    gCommandBuffer = renderer.frameResources[ renderer.frameIndex ].commandBuffer;

    renderer.statDrawCalls = 0;
    renderer.statPSOBinds = 0;
}

teTextureFormat GetSwapchainColorFormat()
{
    return renderer.colorFormat;
}

void teEndFrame()
{
    MTL::Buffer* ubo = renderer.frameResources[ renderer.frameIndex ].uniformBuffer;
    ubo->didModifyRange( NS::Range::Make( 0, renderer.frameResources[ renderer.frameIndex ].uboOffset ) );

    renderer.frameResources[ renderer.frameIndex ].commandBuffer->presentDrawable( gDrawable );

    AddCompletedHandler();

    renderer.frameResources[ renderer.frameIndex ].commandBuffer->commit();

    renderer.frameResources[ renderer.frameIndex ].commandBuffer = nullptr;
    renderer.renderEncoder = nullptr;
    gCommandBuffer = nullptr;
    gDrawable = nullptr;

    renderer.autoReleasePool->release();
    renderer.autoReleasePool = nullptr;
}

void BeginRendering( teTexture2D& color, teTexture2D& depth, teClearFlag clearFlag, const float* clearColor )
{
    if ((int)color.index != -1 && (int)depth.index != -1)
    {
        renderer.renderPassDescriptorFBO->colorAttachments()->object( 0 )->setClearColor( MTL::ClearColor::Make( clearColor[ 0 ], clearColor[ 1 ], clearColor[ 2 ], clearColor[ 3 ] ) );
        renderer.renderPassDescriptorFBO->colorAttachments()->object( 0 )->setLoadAction( clearFlag == teClearFlag::DepthAndColor ? MTL::LoadActionClear : MTL::LoadActionLoad );
        renderer.renderPassDescriptorFBO->colorAttachments()->object( 0 )->setTexture( TextureGetMetalTexture( color.index ) );
        renderer.renderPassDescriptorFBO->colorAttachments()->object( 0 )->setResolveTexture( nullptr );
        renderer.renderPassDescriptorFBO->colorAttachments()->object( 0 )->setStoreAction( MTL::StoreActionStore );
        renderer.renderPassDescriptorFBO->depthAttachment()->setLoadAction( clearFlag != teClearFlag::DontClear ? MTL::LoadActionClear : MTL::LoadActionLoad );
        renderer.renderPassDescriptorFBO->depthAttachment()->setClearDepth( 1 );
        renderer.renderPassDescriptorFBO->depthAttachment()->setTexture( TextureGetMetalTexture( depth.index ) );
        
        renderer.renderEncoder = renderer.frameResources[ renderer.frameIndex ].commandBuffer->renderCommandEncoder( renderer.renderPassDescriptorFBO );
        renderer.renderEncoder->setLabel( NS::String::string( "encoder fbo", NS::UTF8StringEncoding ) );
        renderer.isRenderingToTexture = true;
    }
    else if ((int)color.index == -1 && (int)depth.index == -1)
    {
        renderPassDescriptor->colorAttachments()->object( 0 )->setClearColor( MTL::ClearColor::Make( clearColor[ 0 ], clearColor[ 1 ], clearColor[ 2 ], clearColor[ 3 ] ) );
        renderPassDescriptor->colorAttachments()->object( 0 )->setLoadAction( clearFlag == teClearFlag::DepthAndColor ? MTL::LoadActionClear : MTL::LoadActionLoad );
        renderPassDescriptor->colorAttachments()->object( 0 )->setResolveTexture( nullptr );
        renderPassDescriptor->colorAttachments()->object( 0 )->setStoreAction( MTL::StoreActionStore );
        renderPassDescriptor->depthAttachment()->setLoadAction( clearFlag != teClearFlag::DontClear ? MTL::LoadActionClear : MTL::LoadActionLoad );
        renderPassDescriptor->depthAttachment()->setClearDepth( 1 );
        
        renderer.renderEncoder = renderer.frameResources[ renderer.frameIndex ].commandBuffer->renderCommandEncoder( renderPassDescriptor );
        renderer.renderEncoder->setLabel( NS::String::string( "encoder", NS::UTF8StringEncoding ) );
        renderer.isRenderingToTexture = false;
    }
    else
    {
        tePrint( "BeginRendering got unhandled color/depth case, render pass will not be set correctly!\n" );
    }

    renderer.renderEncoder->setFrontFacingWinding( MTL::WindingClockwise );
    renderer.currentColorFormat = (renderer.isRenderingToTexture ? renderer.renderPassDescriptorFBO : renderPassDescriptor)->colorAttachments()->object( 0 )->texture()->pixelFormat();
    
    renderer.renderEncoder->setFragmentBuffer( BufferGetBuffer( GetLightIndexBuffer() ), 0, 1 );
    renderer.renderEncoder->setFragmentBuffer( BufferGetBuffer( GetPointLightCenterAndRadiusBuffer() ), 0, 2 );
    renderer.renderEncoder->setFragmentBuffer( BufferGetBuffer( GetPointLightColorBuffer() ), 0, 3 );
    renderer.renderEncoder->setFragmentBuffer( BufferGetBuffer( GetSpotLightCenterAndRadiusBuffer() ), 0, 4 );
    renderer.renderEncoder->setFragmentBuffer( BufferGetBuffer( GetSpotLightColorBuffer() ), 0, 5 );
    renderer.renderEncoder->setFragmentBuffer( BufferGetBuffer( GetSpotLightParamBuffer() ), 0, 6 );
}

void EndRendering( teTexture2D& color, teTexture2D& depth )
{
    renderer.renderEncoder->endEncoding();
}

void teBeginSwapchainRendering()
{
    gDrawable = gMetalLayer->nextDrawable();

    if (gDrawable)
    {
        renderPassDescriptor->colorAttachments()->object( 0 )->setTexture( gDrawable->texture() );
    }
    
    teTexture2D nullColor, nullDepth;
    nullColor.index = -1;
    nullDepth.index = -1;
    float clearColor[ 4 ] = { 0, 0, 0, 1 };
    BeginRendering( nullColor, nullDepth, teClearFlag::DepthAndColor, clearColor );
}

void teEndSwapchainRendering()
{
    renderer.renderEncoder->endEncoding();
}

void CopyBuffer( const teBuffer& source, const teBuffer& destination )
{
    teAssert( source.sizeBytes <= destination.sizeBytes );
    
    MTL::CommandBuffer* cmd_buffer =  renderer.commandQueue->commandBuffer();
    cmd_buffer->setLabel( NS::String::string( "blit cmdbuffer", NS::UTF8StringEncoding ) );
    MTL::BlitCommandEncoder* blit_encoder = cmd_buffer->blitCommandEncoder();
    blit_encoder->copyFromBuffer( BufferGetBuffer( source ), 0, BufferGetBuffer( destination ), 0, source.sizeBytes );
    blit_encoder->endEncoding();
    cmd_buffer->commit();
    cmd_buffer->waitUntilCompleted();
}

void CopyBuffer( const teBuffer& source, const teBuffer& destination, bool syncGPU )
{
    CopyBuffer( source, destination );
}

void teFinalizeMeshBuffers()
{
    CopyBuffer( renderer.staticMeshIndexStagingBuffer, renderer.staticMeshIndexBuffer );
    CopyBuffer( renderer.staticMeshUVStagingBuffer, renderer.staticMeshUVBuffer );
    CopyBuffer( renderer.staticMeshPositionStagingBuffer, renderer.staticMeshPositionBuffer );
    CopyBuffer( renderer.staticMeshNormalStagingBuffer, renderer.staticMeshNormalBuffer );
    CopyBuffer( renderer.staticMeshTangentStagingBuffer, renderer.staticMeshTangentBuffer );
}

static int GetPSO( MTL::Function* vertexProgram, MTL::Function* pixelProgram, teBlendMode blendMode, teTopology topology, MTL::PixelFormat colorFormat, MTL::PixelFormat depthFormat, bool isUI )
{
    for (unsigned i = 0; i < MaxPSOs; ++i)
    {
        if (renderer.psos[ i ].blendMode == blendMode && renderer.psos[ i ].topology == topology &&
            renderer.psos[ i ].vertexFunction == vertexProgram && renderer.psos[ i ].pixelFunction == pixelProgram &&
            renderer.psos[ i ].colorFormat == colorFormat &&
            renderer.psos[ i ].depthFormat == depthFormat &&
            renderer.psos[ i ].isUI == isUI)
        {
            return i;
        }
    }
    
    MTL::RenderPipelineDescriptor* pipelineStateDescriptor = MTL::RenderPipelineDescriptor::alloc()->init();
    pipelineStateDescriptor->setRasterSampleCount( 1 );
    pipelineStateDescriptor->setVertexFunction( vertexProgram );
    pipelineStateDescriptor->setFragmentFunction( pixelProgram );
    pipelineStateDescriptor->setInputPrimitiveTopology( topology == teTopology::Triangles ? MTL::PrimitiveTopologyClassTriangle : MTL::PrimitiveTopologyClassLine );
    pipelineStateDescriptor->colorAttachments()->object( 0 )->setPixelFormat( colorFormat );
    pipelineStateDescriptor->colorAttachments()->object( 0 )->setBlendingEnabled( blendMode != teBlendMode::Off );
    pipelineStateDescriptor->colorAttachments()->object( 0 )->setSourceRGBBlendFactor( MTL::BlendFactorSourceAlpha );
    pipelineStateDescriptor->colorAttachments()->object( 0 )->setDestinationRGBBlendFactor( blendMode == teBlendMode::Alpha ? MTL::BlendFactorOneMinusSourceAlpha : MTL::BlendFactorOne );
    pipelineStateDescriptor->colorAttachments()->object( 0 )->setRgbBlendOperation( MTL::BlendOperationAdd );
    pipelineStateDescriptor->colorAttachments()->object( 0 )->setSourceAlphaBlendFactor( MTL::BlendFactorOne );
    pipelineStateDescriptor->colorAttachments()->object( 0 )->setDestinationAlphaBlendFactor( MTL::BlendFactorOneMinusSourceAlpha );
    pipelineStateDescriptor->colorAttachments()->object( 0 )->setAlphaBlendOperation( MTL::BlendOperationAdd );
    pipelineStateDescriptor->setDepthAttachmentPixelFormat( depthFormat );
        
    if (isUI)
    {
        MTL::VertexDescriptor* vertexDesc = MTL::VertexDescriptor::vertexDescriptor();
            
        // Position
        vertexDesc->attributes()->object( 0 )->setFormat( MTL::VertexFormatFloat2 );
        vertexDesc->attributes()->object( 0 )->setBufferIndex( 0 );
        vertexDesc->attributes()->object( 0 )->setOffset( 0 );
            
        // Texcoord
        vertexDesc->attributes()->object( 1 )->setFormat( MTL::VertexFormatFloat2 );
        vertexDesc->attributes()->object( 1 )->setBufferIndex( 0 );
        vertexDesc->attributes()->object( 1 )->setOffset( 4 * 2 );

        // Color
        vertexDesc->attributes()->object( 2 )->setFormat( MTL::VertexFormatUChar4 );
        vertexDesc->attributes()->object( 2 )->setBufferIndex( 0 );
        vertexDesc->attributes()->object( 2 )->setOffset( 4 * 4 );

        vertexDesc->layouts()->object( 0 )->setStride( 4 * 4 + 4 ); // sizeof( ImDrawVert )
        vertexDesc->layouts()->object( 0 )->setStepFunction( MTL::VertexStepFunctionPerVertex );
        vertexDesc->layouts()->object( 0 )->setStepRate( 1 );
            
        pipelineStateDescriptor->setVertexDescriptor( vertexDesc );
    }
        
    NS::Error* error = nullptr;
    MTL::PipelineOption option = MTL::PipelineOptionNone;
        
    int nextFreePsoIndex = -1;
        
    for (unsigned i = 0; i < MaxPSOs && nextFreePsoIndex == -1; ++i)
    {
        if (nextFreePsoIndex == -1 && renderer.psos[ i ].pso == nil)
        {
            nextFreePsoIndex = i;
        }
    }
        
    teAssert( nextFreePsoIndex != -1 );

    renderer.psos[ nextFreePsoIndex ].pso = gDevice->newRenderPipelineState( pipelineStateDescriptor, option, nullptr, &error );
        
    if (!renderer.psos[ nextFreePsoIndex ].pso)
    {
        tePrint( "Failed to create pipeline state, error %s\n", error->localizedDescription()->utf8String() );
    }
        
    unsigned psoIndex = nextFreePsoIndex;
    renderer.psos[ psoIndex ].blendMode = blendMode;
    renderer.psos[ psoIndex ].vertexFunction = vertexProgram;
    renderer.psos[ psoIndex ].pixelFunction = pixelProgram;
    renderer.psos[ psoIndex ].topology = topology;
    renderer.psos[ psoIndex ].colorFormat = colorFormat;
    renderer.psos[ psoIndex ].depthFormat = depthFormat;
    renderer.psos[ psoIndex ].isUI = isUI;

    return psoIndex;
}

void MoveToNextUboOffset()
{
    unsigned mask = 256 - 1; // Intel requires 256-byte alignment, Apple silicon 32. 256 satisfies both.
    unsigned alignedSize = sizeof( PerObjectUboStruct ) + (-sizeof( PerObjectUboStruct ) & mask); // Works only for power of two alignment.
    teAssert( renderer.frameResources[ renderer.frameIndex ].uboOffset + alignedSize <= UniformBufferSize );
    renderer.frameResources[ renderer.frameIndex ].uboOffset += alignedSize;
}

void Draw( const teShader& shader, unsigned positionOffset, unsigned uvOffset, unsigned normalOffset, unsigned tangentOffset, unsigned indexCount, unsigned indexOffset, teBlendMode blendMode, teCullMode cullMode, teDepthMode depthMode, teTopology topology, teFillMode fillMode, unsigned textureIndex,
          teTextureSampler sampler, unsigned normalMapIndex, unsigned shadowMapIndex, unsigned roughnessMapIndex, unsigned /*meshIndex*/, unsigned subMeshIndex )
{
    if (textureIndex == 0)
    {
        textureIndex = renderer.defaultTexture2D.index;
    }
    
    if (normalMapIndex == 0)
    {
        normalMapIndex = renderer.defaultTexture2D.index;
    }

    if (roughnessMapIndex == 0)
    {
        roughnessMapIndex = renderer.defaultTexture2D.index;
    }

    if (shadowMapIndex == 0)
    {
        shadowMapIndex = renderer.defaultTexture2D.index;
    }

    MTL::Texture* textures[] = { TextureGetMetalTexture( textureIndex ), TextureGetMetalTexture( normalMapIndex ), TextureGetMetalTexture( shadowMapIndex ), TextureGetMetalTexture( roughnessMapIndex ) };
    NS::Range rangeTextures = { 0, 4 };
    renderer.renderEncoder->setFragmentTextures( textures, rangeTextures );
    
    renderer.renderEncoder->setFragmentSamplerState( GetSampler( sampler ), 0 );

    MTL::PixelFormat colorFormat = renderer.currentColorFormat;
    MTL::PixelFormat depthFormat;
    if (renderer.isRenderingToTexture)
    {
        depthFormat = renderer.renderPassDescriptorFBO->depthAttachment()->texture()->pixelFormat();
    }
    else
    {
        //depthFormat = MTL::PixelFormatDepth32Float;
        depthFormat = MTL::PixelFormatInvalid;
    }

    const int psoIndex = GetPSO( teShaderGetVertexProgram( shader ), teShaderGetPixelProgram( shader ), blendMode, topology, colorFormat, depthFormat, false );

    renderer.renderEncoder->setRenderPipelineState( renderer.psos[ psoIndex ].pso );
    renderer.renderEncoder->setCullMode( (MTL::CullMode)cullMode );

    if (depthMode == teDepthMode::LessOrEqualWriteOn)
    {
        renderer.renderEncoder->setDepthStencilState( renderer.depthStateLessEqualWriteOn );
    }
    else if (depthMode == teDepthMode::LessOrEqualWriteOff)
    {
        renderer.renderEncoder->setDepthStencilState( renderer.depthStateLessEqualWriteOff );
    }
    else if (depthMode == teDepthMode::NoneWriteOff)
    {
        renderer.renderEncoder->setDepthStencilState( renderer.depthStateNoneWriteOff );
    }

    NS::Range rangeOffsets = { 0, 5 };
    MTL::Buffer* mtlBuffers[] = { renderer.frameResources[ renderer.frameIndex ].uniformBuffer, BufferGetBuffer( renderer.staticMeshPositionBuffer ), BufferGetBuffer( renderer.staticMeshUVBuffer ), BufferGetBuffer( renderer.staticMeshNormalBuffer ), BufferGetBuffer( renderer.staticMeshTangentBuffer ) };
    NS::UInteger offsets[] = { renderer.frameResources[ renderer.frameIndex ].uboOffset, positionOffset, uvOffset, normalOffset, tangentOffset };
    
    renderer.renderEncoder->setTriangleFillMode( fillMode == teFillMode::Solid ? MTL::TriangleFillModeFill : MTL::TriangleFillModeLines );
    renderer.renderEncoder->setFragmentBuffer( renderer.frameResources[ renderer.frameIndex ].uniformBuffer, renderer.frameResources[ renderer.frameIndex ].uboOffset, 0 );
    renderer.renderEncoder->setVertexBuffers( mtlBuffers, offsets, rangeOffsets );
    renderer.renderEncoder->drawIndexedPrimitives( topology == teTopology::Triangles ? MTL::PrimitiveTypeTriangle : MTL::PrimitiveTypeLine,
                              indexCount * 3,
                               MTL::IndexTypeUInt16,
                             BufferGetBuffer( renderer.staticMeshIndexBuffer ),
                       indexOffset);

    MoveToNextUboOffset();
    ++renderer.statDrawCalls;
    ++renderer.statPSOBinds;
}

void teMapUiMemory( unsigned vertexBytes, unsigned indexBytes, void** outVertexMemory, void** outIndexMemory )
{
    teAssert( vertexBytes <= UiBufferBytes );
    teAssert( indexBytes <= UiBufferBytes );

    *outVertexMemory = BufferGetBuffer( renderer.uiVertexBuffer )->contents();
    *outIndexMemory = BufferGetBuffer( renderer.uiIndexBuffer )->contents();
}

void teUnmapUiMemory( unsigned vertexBytes, unsigned indexBytes )
{
}

float teRendererGetStat( teStat stat )
{
    if (stat == teStat::DrawCalls) return (float)renderer.statDrawCalls;
    else if (stat == teStat::PSOBinds) return (float)renderer.statPSOBinds;
    else if (stat == teStat::FrameGpuTimeMs) return gFrameGpuTimeMs;
    return 0;
}

void teUIDrawCall( const teShader& shader, const teTexture2D& fontTex, int displaySizeX, int displaySizeY, int scissorX, int scissorY, unsigned scissorW, unsigned scissorH, unsigned elementCount, unsigned indexOffset, unsigned vertexOffset )
{
    MTL::PixelFormat colorFormat = renderPassDescriptor->colorAttachments()->object( 0 )->texture()->pixelFormat();
    MTL::PixelFormat depthFormat = renderPassDescriptor->depthAttachment()->texture()->pixelFormat();
    const int psoIndex = GetPSO( teShaderGetVertexProgram( shader ), teShaderGetPixelProgram( shader ), teBlendMode::Alpha, teTopology::Triangles, colorFormat, depthFormat, true );
    
    MTL::ScissorRect scissor;
    scissor.x = scissorX;
    scissor.y = scissorY;
    scissor.width = scissorW;
    scissor.height = scissorH;
    
    float displayPosX = 0;
    float displayPosY = 0;
    float L = displayPosX;
    float R = displayPosX + displaySizeX;
    float T = displayPosY;
    float B = displayPosY + displaySizeY;
    float N = 0;
    float F = 1;
    const float orthoProjection[4][4] =
    {
        { 2.0f/(R-L),   0.0f,           0.0f,   0.0f },
        { 0.0f,         2.0f/(T-B),     0.0f,   0.0f },
        { 0.0f,         0.0f,        1/(F-N),   0.0f },
        { (R+L)/(L-R),  (T+B)/(B-T), N/(F-N),   1.0f },
    };
    
    Matrix localToClip;
    localToClip.InitFrom( &orthoProjection[ 0 ][ 0 ] );
    ShaderParams shaderParams = {};
    Matrix identity;
    UpdateUBO( localToClip.m, localToClip.m, localToClip.m, shaderParams, Vec4( 0, 0, 0, 1 ), Vec4( 1, 1, 1, 1 ), Vec4( 1, 1, 1, 1 ), 0, identity.m );

    const unsigned vertexStride = 20; // sizeof( ImDrawVert )
    const unsigned indexStride = 2; // sizeof( ImDrawIdx )
    
    MTL::Viewport viewport;
    viewport.originX = 0;
    viewport.originY = 0;
    viewport.znear = 0;
    viewport.zfar = 1;
    viewport.width = displayPosX + displaySizeX;
    viewport.height = displayPosY + displaySizeY;
    renderer.renderEncoder->setViewport( viewport );

    renderer.renderEncoder->setRenderPipelineState( renderer.psos[ psoIndex ].pso );
    renderer.renderEncoder->setFrontFacingWinding( MTL::WindingCounterClockwise );
    renderer.renderEncoder->setCullMode( MTL::CullModeNone );
    renderer.renderEncoder->setScissorRect( scissor );
    renderer.renderEncoder->setDepthStencilState( renderer.depthStateNoneWriteOff );
    renderer.renderEncoder->setTriangleFillMode( MTL::TriangleFillModeFill );
    renderer.renderEncoder->setVertexBuffer( BufferGetBuffer( renderer.uiVertexBuffer ), 0, 0 );
    renderer.renderEncoder->setVertexBufferOffset( vertexOffset * vertexStride, 0 );
    renderer.renderEncoder->setVertexBuffer( renderer.frameResources[ renderer.frameIndex ].uniformBuffer, renderer.frameResources[ renderer.frameIndex ].uboOffset, 1 );
    renderer.renderEncoder->setFragmentTexture( TextureGetMetalTexture( fontTex.index ), 0 );
    
    renderer.renderEncoder->drawIndexedPrimitives( MTL::PrimitiveTypeTriangle,
                              elementCount,
                               MTL::IndexTypeUInt16,
                             BufferGetBuffer( renderer.uiIndexBuffer ),
                       indexOffset * indexStride );
    
    MoveToNextUboOffset();
    ++renderer.statDrawCalls;
    ++renderer.statPSOBinds;
}

void DrawLines()
{
    if (renderer.lineCount == 0 || renderer.lineShader.index == 0)
    {
        return;
    }

    PushGroupMarker( "Lines" );

    MTL::PixelFormat colorFormat = renderer.renderPassDescriptorFBO->colorAttachments()->object( 0 )->texture()->pixelFormat();
    MTL::PixelFormat depthFormat = renderer.renderPassDescriptorFBO->depthAttachment()->texture()->pixelFormat();
    const int psoIndex = GetPSO( teShaderGetVertexProgram( renderer.lineShader ), teShaderGetPixelProgram( renderer.lineShader ), teBlendMode::Off, teTopology::Lines, colorFormat, depthFormat, false );

    renderer.renderEncoder->setRenderPipelineState( renderer.psos[ psoIndex ].pso );
    renderer.renderEncoder->setFrontFacingWinding( MTL::WindingCounterClockwise );
    renderer.renderEncoder->setCullMode( MTL::CullModeNone );
    renderer.renderEncoder->setDepthStencilState( renderer.depthStateLessEqualWriteOff );
    renderer.renderEncoder->setTriangleFillMode( MTL::TriangleFillModeFill );
    renderer.renderEncoder->setVertexBuffer( BufferGetBuffer( renderer.lineVertexBuffer ), 0, 1 );
    renderer.renderEncoder->setVertexBufferOffset( 0, 0 );
    renderer.renderEncoder->setVertexBuffer( renderer.frameResources[ renderer.frameIndex ].uniformBuffer, renderer.frameResources[ renderer.frameIndex ].uboOffset, 0 );
    renderer.renderEncoder->setFragmentTexture( TextureGetMetalTexture( renderer.defaultTexture2D.index ), 0 );

    renderer.renderEncoder->drawPrimitives( MTL::PrimitiveTypeLine, 0, renderer.lineCount, 1 );
    
    MoveToNextUboOffset();
    ++renderer.statDrawCalls;
    ++renderer.statPSOBinds;

    PopGroupMarker();
}

void teRendererUpdateLineBuffer( const teShader& shader, const struct Vec3* lines, unsigned count )
{
    renderer.lineShader = shader;
    renderer.lineCount = count;
    UpdateStagingBuffer( renderer.lineVertexBuffer, &lines[ 0 ].x, count * sizeof( Vec3 ), 0 );
}

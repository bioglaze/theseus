#include <Metal/Metal.hpp>
#include "texture.h"
#include "file.h"
#include "te_stdlib.h"

bool LoadTGA( const teFile& file, unsigned& outWidth, unsigned& outHeight, unsigned& outDataBeginOffset, unsigned& outBitsPerPixel );
bool LoadDDS( const teFile& fileContents, unsigned& outWidth, unsigned& outHeight, teTextureFormat& outFormat, unsigned& outMipLevelCount, unsigned( &outMipOffsets )[ 15 ] );
teTextureCube GetDefaultTextureCube();
teTexture2D GetDefaultTexture2D();

extern MTL::Device* gDevice;
extern MTL::CommandQueue* gCommandQueue;

struct teTextureImpl
{
    MTL::Texture* metalTexture = nullptr;
    MTL::PixelFormat format;
    unsigned flags = 0;
    unsigned width = 0;
    unsigned height = 0;
    unsigned mipLevelCount = 1;
    char path[ 280 ] = {};
};

teTextureImpl textures[ TextureCount ];
unsigned textureCount = 0;

static inline unsigned Max2( unsigned x, unsigned y ) noexcept
{
    return x > y ? x : y;
}

static MTL::PixelFormat GetPixelFormat( teTextureFormat aeFormat )
{
    if (aeFormat == teTextureFormat::BC1)
    {
        return MTL::PixelFormatBC1_RGBA;
    }
    else if (aeFormat == teTextureFormat::BC1_SRGB)
    {
        return MTL::PixelFormatBC1_RGBA_sRGB;
    }
    else if (aeFormat == teTextureFormat::BC2)
    {
        return MTL::PixelFormatBC2_RGBA;
    }
    else if (aeFormat == teTextureFormat::BC2_SRGB)
    {
        return MTL::PixelFormatBC2_RGBA_sRGB;
    }
    else if (aeFormat == teTextureFormat::BC3)
    {
        return MTL::PixelFormatBC3_RGBA;
    }
    else if (aeFormat == teTextureFormat::BC3_SRGB)
    {
        return MTL::PixelFormatBC3_RGBA_sRGB;
    }
    else if (aeFormat == teTextureFormat::BC4U)
    {
        return MTL::PixelFormatBC4_RUnorm;
    }
    else if (aeFormat == teTextureFormat::BC4S)
    {
        return MTL::PixelFormatBC4_RSnorm;
    }
    else if (aeFormat == teTextureFormat::BC5U)
    {
        return MTL::PixelFormatBC5_RGUnorm;
    }
    else if (aeFormat == teTextureFormat::BC5S)
    {
        return MTL::PixelFormatBC5_RGSnorm;
    }
    else if (aeFormat == teTextureFormat::R32G32F)
    {
        return MTL::PixelFormatRG32Float;
    }
    else if (aeFormat == teTextureFormat::R32F)
    {
        return MTL::PixelFormatR32Float;
    }
    else if (aeFormat == teTextureFormat::R32G32B32A32F)
    {
        return MTL::PixelFormatRGBA32Float;
    }
    else if (aeFormat == teTextureFormat::R16G16B16A16F)
    {
        return MTL::PixelFormatRGBA16Float;
    }
    else if (aeFormat == teTextureFormat::Depth32F)
    {
        return MTL::PixelFormatDepth32Float;
    }
    else if (aeFormat == teTextureFormat::BGRA_sRGB)
    {
        return MTL::PixelFormatBGRA8Unorm_sRGB;
    }
    else if (aeFormat == teTextureFormat::BGRA)
    {
        return MTL::PixelFormatBGRA8Unorm;
    }
    else if (aeFormat == teTextureFormat::RGBA_sRGB)
    {
        return MTL::PixelFormatRGBA8Unorm_sRGB;
    }
    else if (aeFormat == teTextureFormat::Depth32F_S8)
    {
        return MTL::PixelFormatDepth32Float_Stencil8;
    }
    
    teAssert( !"unhandled pixel format" );
    
    return MTL::PixelFormatRGBA8Unorm_sRGB;
}

MTL::Texture* TextureGetMetalTexture( unsigned index )
{
    return textures[ index ].metalTexture;
}

unsigned TextureGetFlags( unsigned index )
{
    return textures[ index ].flags;
}

const char* teTexture2DGetPath( const teTexture2D& texture )
{
    return textures[ texture.index ].path;
}

teTexture2D teCreateTexture2D( unsigned width, unsigned height, unsigned flags, teTextureFormat format, const char* debugName )
{
    teAssert( textureCount + 1 < TextureCount );

    const unsigned index = ++textureCount;

    teTextureImpl& tex = textures[ index ];
    tex.width = width;
    tex.height = height;
    tex.flags = flags;
    tex.mipLevelCount = 1;

    teTexture2D outTex;
    outTex.index = index;
    outTex.format = format;

    MTL::PixelFormat pixelFormat = GetPixelFormat( format );
    tex.format = pixelFormat;

    MTL::TextureDescriptor* textureDescriptor =
    MTL::TextureDescriptor::texture2DDescriptor( pixelFormat,
                                                       width,
                                                      height,
                                                   false);
    textureDescriptor->setUsage( MTL::TextureUsageShaderRead );
    
    if (flags & teTextureFlags::RenderTexture)
    {
        textureDescriptor->setUsage( MTL::TextureUsageShaderRead | MTL::TextureUsageRenderTarget );
    }
    
    if (flags & teTextureFlags::UAV)
    {
        textureDescriptor->setUsage( textureDescriptor->usage() | MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite );
    }

    textureDescriptor->setStorageMode( MTL::StorageModePrivate );
    tex.metalTexture = gDevice->newTexture( textureDescriptor );
    tex.metalTexture->setLabel( NS::String::string( debugName ? debugName : "<unnamed>", NS::StringEncoding::UTF8StringEncoding ) );

    return outTex;
}

teTextureCube teCreateTextureCube( unsigned dimension, unsigned flags )
{
    teAssert( textureCount + 1 < TextureCount );

    const unsigned index = ++textureCount;

    teTextureImpl& tex = textures[ index ];
    tex.width = dimension;
    tex.height = dimension;
    tex.flags = 0;
    tex.mipLevelCount = 1;

    teTextureCube outTex;
    outTex.index = index;
    outTex.format = teTextureFormat::BGRA_sRGB;

    tex.format = MTL::PixelFormatBGRA8Unorm_sRGB;

    MTL::TextureDescriptor* textureDescriptor =
    MTL::TextureDescriptor::textureCubeDescriptor( tex.format,
                                                   tex.width,
                                                   (flags & teTextureFlags::GenerateMips) ? true : false );
    textureDescriptor->setUsage( MTL::TextureUsageShaderRead );
    textureDescriptor->setStorageMode( MTL::StorageModePrivate );
    tex.metalTexture = gDevice->newTexture( textureDescriptor );
    tex.metalTexture->setLabel( NS::String::string( "teCreateTextureCube", NS::StringEncoding::UTF8StringEncoding ) );
    tex.mipLevelCount = tex.metalTexture->mipmapLevelCount();
    
    return outTex;
}

void teTextureGetDimension( teTexture2D texture, unsigned& outWidth, unsigned& outHeight )
{
    outWidth = textures[ texture.index ].width;
    outHeight = textures[ texture.index ].height;
}

teTexture2D teLoadTexture( const teFile& file, unsigned flags, void* pixels, int pixelsWidth, int pixelsHeight, teTextureFormat pixelsFormat )
{
    teAssert( textureCount + 1 < TextureCount );
    teAssert( !(flags & teTextureFlags::UAV) );

    teTexture2D outTexture;
    outTexture.index = ++textureCount;
    outTexture.format = strstr( file.path, "_n." ) ? teTextureFormat::BGRA : teTextureFormat::BGRA_sRGB;
    teTextureImpl& tex = textures[ outTexture.index ];
    tex.flags = flags;
    tex.format = strstr( file.path, "_n." ) ? MTL::PixelFormatBGRA8Unorm : MTL::PixelFormatBGRA8Unorm_sRGB;
    teMemcpy( tex.path, file.path, sizeof( file.path ) );

    if (file.data == nullptr && pixels == nullptr)
    {
        outTexture.index = GetDefaultTexture2D().index;
        --textureCount;
        return outTexture;
    }
    
    unsigned multiplier = 1;
    unsigned offset = 0;
    
    if (strstr( file.path, ".tga" ) || strstr( file.path, ".TGA" ))
    {
        unsigned bitsPerPixel = 24;
        bool res = LoadTGA( file, tex.width, tex.height, offset, bitsPerPixel );

        if (!res)
        {
            outTexture.index = GetDefaultTexture2D().index;
            --textureCount;
            return outTexture;
        }

        multiplier = 4;

        if (bitsPerPixel == 24)
        {
            tePrint( "24-bit .tga is not currently supported, must be 32-bit: %s\n", file.path );
            outTexture.index = GetDefaultTexture2D().index;
            --textureCount;
            return outTexture;
        }

        MTL::TextureDescriptor* stagingDescriptor =
        MTL::TextureDescriptor::texture2DDescriptor( tex.format,
                                                           tex.width,
                                                          tex.height,
                                                       (flags & teTextureFlags::GenerateMips) ? true : false );
        MTL::Texture* stagingTexture = gDevice->newTexture( stagingDescriptor );
        NS::String* label = NS::String::string( file.path, NS::StringEncoding::UTF8StringEncoding );
        NS::String* stagingLabel = NS::String::string( " staging", NS::StringEncoding::UTF8StringEncoding );
        NS::String* label2 = label->stringByAppendingString( stagingLabel );
        stagingTexture->setLabel( label2 );

        MTL::Region region = MTL::Region::Make2D( 0, 0, tex.width, tex.height );
        stagingTexture->replaceRegion( region, 0, &file.data[ offset ], tex.width * multiplier );

        stagingDescriptor->setUsage( MTL::TextureUsageShaderRead );
        stagingDescriptor->setStorageMode( MTL::StorageModePrivate );
        tex.metalTexture = gDevice->newTexture( stagingDescriptor );
        tex.metalTexture->setLabel( NS::String::string( file.path, NS::StringEncoding::UTF8StringEncoding ) );

        MTL::CommandBuffer* cmdBuffer = gCommandQueue->commandBuffer();
        MTL::BlitCommandEncoder* blitEncoder = cmdBuffer->blitCommandEncoder();
        blitEncoder->copyFromTexture( stagingTexture,
                      0,
                      0,
                      MTL::Origin::Make( 0, 0, 0 ),
                      MTL::Size::Make( tex.width, tex.height, 1 ),
                      tex.metalTexture,
                      0,
                      0,
                      MTL::Origin::Make( 0, 0, 0 ) );
        if ((flags & teTextureFlags::GenerateMips))
        {
            blitEncoder->generateMipmaps( tex.metalTexture );
            tex.mipLevelCount = tex.metalTexture->mipmapLevelCount();
        }
        
        blitEncoder->endEncoding();
        cmdBuffer->commit();
        cmdBuffer->waitUntilCompleted();
        stagingTexture->release();
    }
    else if (pixels != nullptr)
    {
        tex.width = pixelsWidth;
        tex.height = pixelsHeight;
        tex.format = GetPixelFormat( pixelsFormat );
        outTexture.format = pixelsFormat;
        
        MTL::TextureDescriptor* stagingDescriptor =
        MTL::TextureDescriptor::texture2DDescriptor( tex.format,
                                                           tex.width,
                                                          tex.height,
                                                       (flags & teTextureFlags::GenerateMips) ? true : false );
        MTL::Texture* stagingTexture = gDevice->newTexture( stagingDescriptor );
        NS::String* label = NS::String::string( file.path, NS::StringEncoding::UTF8StringEncoding );
        NS::String* stagingLabel = NS::String::string( " staging", NS::StringEncoding::UTF8StringEncoding );
        NS::String* label2 = label->stringByAppendingString( stagingLabel );
        stagingTexture->setLabel( label2 );

        multiplier = 4; // FIXME: Other than RGBA formats probably need to change this.
        MTL::Region region = MTL::Region::Make2D( 0, 0, tex.width, tex.height );
        stagingTexture->replaceRegion( region, 0, pixels, tex.width * multiplier );

        stagingDescriptor->setUsage( MTL::TextureUsageShaderRead );
        stagingDescriptor->setStorageMode( MTL::StorageModePrivate );
        tex.metalTexture = gDevice->newTexture( stagingDescriptor );
        tex.metalTexture->setLabel( NS::String::string( file.path, NS::StringEncoding::UTF8StringEncoding ) );

        MTL::CommandBuffer* cmdBuffer = gCommandQueue->commandBuffer();
        MTL::BlitCommandEncoder* blitEncoder = cmdBuffer->blitCommandEncoder();
        blitEncoder->copyFromTexture( stagingTexture,
                      0,
                      0,
                      MTL::Origin::Make( 0, 0, 0 ),
                      MTL::Size::Make( tex.width, tex.height, 1 ),
                      tex.metalTexture,
                      0,
                      0,
                      MTL::Origin::Make( 0, 0, 0 ) );
        if ((flags & teTextureFlags::GenerateMips))
        {
            blitEncoder->generateMipmaps( tex.metalTexture );
            tex.mipLevelCount = tex.metalTexture->mipmapLevelCount();
        }

        blitEncoder->endEncoding();
        cmdBuffer->commit();
        cmdBuffer->waitUntilCompleted();
        stagingTexture->release();
    }
    else if (strstr( file.path, ".dds" ) || strstr( file.path, ".DDS" ))
    {
        unsigned mipOffsets[ 15 ] = {};
        bool loadRes = LoadDDS( file, tex.width, tex.height, outTexture.format, tex.mipLevelCount, mipOffsets  );

        if (!loadRes)
        {
            outTexture.index = GetDefaultTexture2D().index;
            --textureCount;
            return outTexture;
        }

        tex.format = GetPixelFormat( outTexture.format );
        multiplier = (outTexture.format == teTextureFormat::BC1 || outTexture.format == teTextureFormat::BC1_SRGB || 
                      outTexture.format == teTextureFormat::BC4U || outTexture.format == teTextureFormat::BC4S) ? 2 : 4;
        
        if (outTexture.format == teTextureFormat::R32G32F || outTexture.format == teTextureFormat::R16G16B16A16F)
        {
            multiplier = 8;
        }
        else if (outTexture.format == teTextureFormat::R32G32B32A32F)
        {
            multiplier = 16;
        }

        if (!(flags & teTextureFlags::GenerateMips))
        {
            tex.mipLevelCount = 1;
        }
        
        MTL::TextureDescriptor* stagingDescriptor =
        MTL::TextureDescriptor::texture2DDescriptor( tex.format,
                                                           tex.width,
                                                          tex.height,
                                                       (flags & teTextureFlags::GenerateMips) ? true : false );
        stagingDescriptor->setMipmapLevelCount( tex.mipLevelCount );
        MTL::Texture* stagingTexture = gDevice->newTexture( stagingDescriptor );
        NS::String* label = NS::String::string( file.path, NS::StringEncoding::UTF8StringEncoding );
        NS::String* stagingLabel = NS::String::string( " staging", NS::StringEncoding::UTF8StringEncoding );
        NS::String* label2 = label->stringByAppendingString( stagingLabel );
        stagingTexture->setLabel( label2 );

        for (unsigned mipIndex = 0; mipIndex < tex.mipLevelCount; ++mipIndex)
        {
            const unsigned mipWidth = Max2( tex.width >> mipIndex, 1 );
            const unsigned mipHeight = Max2( tex.height >> mipIndex, 1 );
            unsigned mipBytesPerRow = mipWidth * multiplier;
            
            if (mipBytesPerRow < 16 && (tex.format == MTL::PixelFormatBC5_RGUnorm || tex.format == MTL::PixelFormatBC5_RGSnorm))
            {
                mipBytesPerRow = 16;
            }

            if (mipBytesPerRow < 8)
            {
                mipBytesPerRow = 8;
            }
            
            MTL::Region region = MTL::Region::Make2D( 0, 0, mipWidth, mipHeight );
            stagingTexture->replaceRegion( region, mipIndex, &file.data[ mipOffsets[ mipIndex ] ], mipBytesPerRow );
        }

        stagingDescriptor->setUsage( MTL::TextureUsageShaderRead );
        stagingDescriptor->setStorageMode( MTL::StorageModePrivate );
        tex.metalTexture = gDevice->newTexture( stagingDescriptor );
        tex.metalTexture->setLabel( NS::String::string( file.path, NS::StringEncoding::UTF8StringEncoding ) );

        MTL::CommandBuffer* cmdBuffer = gCommandQueue->commandBuffer();
        cmdBuffer->setLabel( NS::String::string( "BlitCommandBuffer", NS::StringEncoding::UTF8StringEncoding ) );

        MTL::BlitCommandEncoder* blitEncoder = cmdBuffer->blitCommandEncoder();

        for (unsigned mipIndex = 0; mipIndex < tex.mipLevelCount; ++mipIndex)
        {
            const unsigned mipWidth = Max2( tex.width >> mipIndex, 1 );
            const unsigned mipHeight = Max2( tex.height >> mipIndex, 1 );

            blitEncoder->copyFromTexture( stagingTexture,
                              0,
                              mipIndex,
                             MTL::Origin::Make( 0, 0, 0 ),
                               MTL::Size::Make( mipWidth, mipHeight, 1 ),
                                tex.metalTexture,
                         0,
                         mipIndex,
                        MTL::Origin::Make( 0, 0, 0 ) );
        }
        
        blitEncoder->endEncoding();
        cmdBuffer->commit();
        cmdBuffer->waitUntilCompleted();
        stagingTexture->release();
    }
    else
    {
        teAssert( !"Unknown texture extension!" );
        outTexture.index = GetDefaultTexture2D().index;
        --textureCount;
    }
    
    return outTexture;
}

teTextureCube teLoadTexture( const teFile& negX, const teFile& posX, const teFile& negY, const teFile& posY, const teFile& negZ, const teFile& posZ, unsigned flags )
{
    teAssert( textureCount + 1 < TextureCount );
    teAssert( !(flags & teTextureFlags::UAV) );

    teTextureCube outTexture;
    outTexture.index = ++textureCount;
    teTextureImpl& tex = textures[ outTexture.index ];
    tex.flags = flags;

    if (strstr( negX.path, ".dds" ) || strstr( negX.path, ".DDS" ))
    {
        // This code assumes that all cube map faces have the same format/dimension.
        unsigned multiplier = 1;
        unsigned mipOffsets[ 15 ] = {};
        
        bool loadRes = LoadDDS( negX, tex.width, tex.height, outTexture.format, tex.mipLevelCount, mipOffsets );
        if (!loadRes)
        {
            outTexture.index = GetDefaultTextureCube().index;
            --textureCount;
            return outTexture;
        }

        tex.format = GetPixelFormat( outTexture.format );
        multiplier = (outTexture.format == teTextureFormat::BC1 || outTexture.format == teTextureFormat::BC1_SRGB || 
                      outTexture.format == teTextureFormat::BC4U || outTexture.format == teTextureFormat::BC4S) ? 2 : 4;

        if (outTexture.format == teTextureFormat::R32G32B32A32F)
        {
            multiplier = 16;
        }
        else if (outTexture.format == teTextureFormat::R32G32F)
        {
            multiplier = 8;
        }
        else if (outTexture.format == teTextureFormat::R32F)
        {
            multiplier = 4;
        }

        if (!(flags & teTextureFlags::GenerateMips))
        {
            tex.mipLevelCount = 1;
        }
        
        MTL::TextureDescriptor* stagingDescriptor =
        MTL::TextureDescriptor::textureCubeDescriptor( tex.format,
                                                           tex.width,
                                                       (flags & teTextureFlags::GenerateMips) ? true : false );
        stagingDescriptor->setMipmapLevelCount( tex.mipLevelCount );
        MTL::Texture* stagingTexture = gDevice->newTexture( stagingDescriptor );
        NS::String* label = NS::String::string( negX.path, NS::StringEncoding::UTF8StringEncoding );
        NS::String* stagingLabel = NS::String::string( " staging", NS::StringEncoding::UTF8StringEncoding );
        NS::String* label2 = label->stringByAppendingString( stagingLabel );
        stagingTexture->setLabel( label2 );

        const unsigned char* datas[ 6 ] = { posX.data, negX.data, posY.data, negY.data, posZ.data, negZ.data };
        
        for (int face = 0; face < 6; ++face)
        {
            for (unsigned mipIndex = 0; mipIndex < tex.mipLevelCount; ++mipIndex)
            {
                unsigned mipWidth  = Max2( tex.width >> mipIndex, 1 );
                unsigned mipHeight = Max2( tex.height >> mipIndex, 1 );
                unsigned mipBytesPerRow = mipWidth * multiplier;
            
                if (mipBytesPerRow < 16 && (tex.format == MTL::PixelFormatBC5_RGUnorm || tex.format == MTL::PixelFormatBC5_RGSnorm))
                {
                    mipBytesPerRow = 16;
                }

                if (mipBytesPerRow < 8)
                {
                    mipBytesPerRow = 8;
                }

                MTL::Region region = MTL::Region::Make2D( 0, 0, mipWidth, mipHeight );
                stagingTexture->replaceRegion( region, mipIndex, face, datas[ face ] + mipOffsets[ mipIndex ], mipBytesPerRow, 0 );
            }
        }

        stagingDescriptor->setUsage( MTL::TextureUsageShaderRead );
        stagingDescriptor->setStorageMode( MTL::StorageModePrivate );
        tex.metalTexture = gDevice->newTexture( stagingDescriptor );
        tex.metalTexture->setLabel( NS::String::string( negX.path, NS::StringEncoding::UTF8StringEncoding ) );

        MTL::CommandBuffer* cmdBuffer = gCommandQueue->commandBuffer();
        MTL::BlitCommandEncoder* blitEncoder = cmdBuffer->blitCommandEncoder();

        for (unsigned mipIndex = 0; mipIndex < stagingTexture->mipmapLevelCount(); ++mipIndex)
        {
            for (unsigned faceIndex = 0; faceIndex < 6; ++faceIndex)
            {
                blitEncoder->copyFromTexture( stagingTexture,
                                  faceIndex,
                                  mipIndex,
                                 MTL::Origin::Make( 0, 0, 0 ),
                                   MTL::Size::Make( Max2( tex.width >> mipIndex, 1 ), Max2( tex.height >> mipIndex, 1 ), 1 ),
                                    tex.metalTexture,
                             faceIndex,
                             mipIndex,
                            MTL::Origin::Make( 0, 0, 0 ) );
            }
        }

        blitEncoder->endEncoding();
        cmdBuffer->commit();
        cmdBuffer->waitUntilCompleted();
        stagingTexture->release();
    }
    else if (strstr( negX.path, ".tga" ) || strstr( negX.path, ".TGA" ))
    {
        outTexture.format = teTextureFormat::BGRA_sRGB;

        unsigned bitsPerPixel = 24;
        unsigned offset = 0;
        bool res = LoadTGA( negX, tex.width, tex.height, offset, bitsPerPixel );

        if (bitsPerPixel == 24 || !res)
        {
            tePrint( "TGA loading failed! Possible reason: 24-bit .tga is not currently supported, must be 32-bit: %s\n", negX.path );
            outTexture.index = GetDefaultTextureCube().index;
            --textureCount;
            return outTexture;
        }

        tex.format = MTL::PixelFormatBGRA8Unorm_sRGB;

        MTL::TextureDescriptor* stagingDescriptor =
        MTL::TextureDescriptor::textureCubeDescriptor( tex.format,
                                                       tex.width,
                                                       (flags & teTextureFlags::GenerateMips) ? true : false );
        MTL::Texture* stagingTexture = gDevice->newTexture( stagingDescriptor );
        NS::String* label = NS::String::string( negX.path, NS::StringEncoding::UTF8StringEncoding );
        NS::String* stagingLabel = NS::String::string( " staging", NS::StringEncoding::UTF8StringEncoding );
        NS::String* label2 = label->stringByAppendingString( stagingLabel );
        stagingTexture->setLabel( label2 );

        const unsigned char* datas[ 6 ] = { posX.data, negX.data, posY.data, negY.data, posZ.data, negZ.data };
        MTL::Region region = MTL::Region::Make2D( 0, 0, tex.width, tex.width );
        
        unsigned multiplier = 4;

        for (int face = 0; face < 6; ++face)
        {
            stagingTexture->replaceRegion( region, 0, face, datas[ face ] + offset, multiplier * tex.width, 0 );
        }

        stagingDescriptor->setUsage( MTL::TextureUsageShaderRead );
        stagingDescriptor->setStorageMode( MTL::StorageModePrivate );

        tex.metalTexture = gDevice->newTexture( stagingDescriptor );
        tex.metalTexture->setLabel( NS::String::string( negX.path, NS::StringEncoding::UTF8StringEncoding ) );
        tex.mipLevelCount = tex.metalTexture->mipmapLevelCount();

        MTL::CommandBuffer* cmdBuffer = gCommandQueue->commandBuffer();
        MTL::BlitCommandEncoder* blitEncoder = cmdBuffer->blitCommandEncoder();

        for (unsigned faceIndex = 0; faceIndex < 6; ++faceIndex)
        {
            blitEncoder->copyFromTexture( stagingTexture,
                              faceIndex,
                              0,
                              MTL::Origin::Make( 0, 0, 0 ),
                              MTL::Size::Make( tex.width, tex.height, 1 ),
                              tex.metalTexture,
                              faceIndex,
                              0,
                        MTL::Origin::Make( 0, 0, 0 ) );
        }

        if ((flags & teTextureFlags::GenerateMips))
        {
            blitEncoder->generateMipmaps( tex.metalTexture );
        }

        blitEncoder->endEncoding();
        cmdBuffer->commit();
        cmdBuffer->waitUntilCompleted();
        
        stagingTexture->release();
    }
    else
    {
        tePrint( "Unsupported texture extension: %s\n", negX.path );
        outTexture.index = GetDefaultTextureCube().index;
        --textureCount;
        return outTexture;
    }

    return outTexture;
}


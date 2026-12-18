#include "audio.h"
#include <alsa/asoundlib.h>
#include <atomic>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "file.h"
#include "te_stdlib.h"

int16_t* LoadWAV( teFile& file, int& outSampleRate, int& outChannelCount, int& outFrameCount );

static constexpr unsigned MaxAudioClipsInternal = 1000;
static constexpr unsigned MaxVoices = 32;
static constexpr unsigned MixSampleRate = 48000; // Clips are resampled into this, ALSA converts it to the hardware rate if needed.
static constexpr unsigned MixChannelCount = 2;
static constexpr unsigned MixFrameCount = 256; // Frames mixed per iteration of the mixer thread.
static constexpr unsigned MixLatencyMicroseconds = 50000;

// A slot is owned by the caller of PlayAudioClip while it's Claimed and by the mixer thread while it's Active.
enum VoiceState
{
    VoiceFree = 0,
    VoiceClaimed = 1,
    VoiceActive = 2
};

struct Voice
{
    std::atomic< int > state{ VoiceFree };
    unsigned clipIndex = 0;
    double position = 0;  // Playback position in source frames.
    double rateRatio = 1; // Source frames advanced per output frame.
};

struct AudioDevice
{
    snd_pcm_t* device = nullptr;
    pthread_t thread = {};
    std::atomic< bool > running{ false };
};

AudioDevice gAudioDevice;

struct AudioClipInternal
{
    int channelCount = 0;
    int sampleRate = 0;
    int frameCount = 0;
    teFile wavFile;
    int16_t* data = nullptr;
};

AudioClipInternal audioClipInternals[ MaxAudioClipsInternal ]; // Indexed by audio_common.cpp audioClipIndex

Voice gVoices[ MaxVoices ];

// Mixes a voice into an interleaved stereo buffer. Returns false once the clip has been played to the end.
static bool MixVoice( Voice& voice, float* dst, unsigned frameCount )
{
    const AudioClipInternal& clip = audioClipInternals[ voice.clipIndex ];
    const unsigned srcFrames = unsigned( clip.frameCount );
    const unsigned srcChannels = unsigned( clip.channelCount );
    const unsigned rightOffset = srcChannels - 1; // Mono clips use the same sample for both sides.
    constexpr float Int16ToFloat = 1.0f / 32768.0f;

    for (unsigned frame = 0; frame < frameCount; ++frame)
    {
        const unsigned srcFrame = unsigned( voice.position );

        if (srcFrame >= srcFrames)
        {
            return false;
        }

        // The last frame interpolates against itself so that the clip doesn't read past its data.
        const unsigned nextFrame = (srcFrame + 1 < srcFrames) ? srcFrame + 1 : srcFrame;
        const float t = float( voice.position - srcFrame );

        const int16_t* src0 = clip.data + size_t( srcFrame ) * srcChannels;
        const int16_t* src1 = clip.data + size_t( nextFrame ) * srcChannels;

        const float l0 = src0[ 0 ] * Int16ToFloat;
        const float r0 = src0[ rightOffset ] * Int16ToFloat;
        const float l1 = src1[ 0 ] * Int16ToFloat;
        const float r1 = src1[ rightOffset ] * Int16ToFloat;

        dst[ frame * 2 + 0 ] += l0 + (l1 - l0) * t;
        dst[ frame * 2 + 1 ] += r0 + (r1 - r0) * t;

        voice.position += voice.rateRatio;
    }

    return true;
}

static void MixVoices( int16_t* dst )
{
    float mix[ MixFrameCount * MixChannelCount ] = {};

    for (unsigned i = 0; i < MaxVoices; ++i)
    {
        if (gVoices[ i ].state.load() == VoiceActive && !MixVoice( gVoices[ i ], mix, MixFrameCount ))
        {
            gVoices[ i ].state.store( VoiceFree );
        }
    }

    for (unsigned i = 0; i < MixFrameCount * MixChannelCount; ++i)
    {
        const float sample = mix[ i ] < -1.0f ? -1.0f : (mix[ i ] > 1.0f ? 1.0f : mix[ i ]);
        dst[ i ] = int16_t( sample * 32767.0f );
    }
}

// Writes MixFrameCount frames. Returns false if the device failed in a way that can't be recovered from.
static bool WriteToDevice( const int16_t* samples )
{
    unsigned written = 0;

    while (written < MixFrameCount && gAudioDevice.running.load())
    {
        snd_pcm_sframes_t result = snd_pcm_writei( gAudioDevice.device, samples + written * MixChannelCount, MixFrameCount - written );

        if (result > 0)
        {
            written += unsigned( result );
            continue;
        }

        if (result == 0 || result == -EAGAIN)
        {
            // The buffer is full. The timeout is only here so that shutdown isn't blocked if the device stops consuming.
            result = snd_pcm_wait( gAudioDevice.device, 200 );
        }

        if (result < 0)
        {
            // Handles underruns and suspends, after which the write is retried.
            const int err = snd_pcm_recover( gAudioDevice.device, int( result ), 1 );

            if (err < 0)
            {
                tePrint( "Audio playback failed, audio is disabled: %s\n", snd_strerror( err ) );
                return false;
            }
        }
    }

    return true;
}

static void* AudioThread( void* )
{
    int16_t samples[ MixFrameCount * MixChannelCount ];

    while (gAudioDevice.running.load())
    {
        MixVoices( samples );

        if (!WriteToDevice( samples ))
        {
            gAudioDevice.running.store( false );
        }
    }

    return nullptr;
}

static void ShutdownAudio()
{
    gAudioDevice.running.store( false );
    pthread_join( gAudioDevice.thread, nullptr );
    snd_pcm_close( gAudioDevice.device );
    gAudioDevice.device = nullptr;
}

void InitAudio()
{
    int err = snd_pcm_open( &gAudioDevice.device, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK );

    if (err < 0)
    {
        tePrint( "Unable to open sound device, audio is disabled: %s\n", snd_strerror( err ) );
        gAudioDevice.device = nullptr;
        return;
    }

    err = snd_pcm_set_params( gAudioDevice.device,
                              SND_PCM_FORMAT_S16, // Native endian
                              SND_PCM_ACCESS_RW_INTERLEAVED,
                              MixChannelCount,
                              MixSampleRate,
                              1,
                              MixLatencyMicroseconds );

    if (err < 0)
    {
        tePrint( "Unable to configure sound device, audio is disabled: %s\n", snd_strerror( err ) );
        snd_pcm_close( gAudioDevice.device );
        gAudioDevice.device = nullptr;
        return;
    }

    gAudioDevice.running.store( true );
    err = pthread_create( &gAudioDevice.thread, nullptr, AudioThread, nullptr );

    if (err != 0)
    {
        tePrint( "Unable to create the mixer thread, audio is disabled: %s\n", strerror( err ) );
        gAudioDevice.running.store( false );
        snd_pcm_close( gAudioDevice.device );
        gAudioDevice.device = nullptr;
        return;
    }

    atexit( ShutdownAudio );
}

void LoadAudioWAV( const teFile& file, unsigned clipIndex )
{
    audioClipInternals[ clipIndex ].wavFile.data = (unsigned char*)teMalloc( file.size );
    audioClipInternals[ clipIndex ].wavFile.size = file.size;
    teMemcpy( audioClipInternals[ clipIndex ].wavFile.data, file.data, file.size );
    teMemcpy( audioClipInternals[ clipIndex ].wavFile.path, file.path, sizeof( file.path ) );

    audioClipInternals[ clipIndex ].data = LoadWAV( audioClipInternals[ clipIndex ].wavFile, audioClipInternals[ clipIndex ].sampleRate, audioClipInternals[ clipIndex ].channelCount, audioClipInternals[ clipIndex ].frameCount );

    if (!audioClipInternals[ clipIndex ].data)
    {
        teFree( audioClipInternals[ clipIndex ].wavFile.data );
        audioClipInternals[ clipIndex ].wavFile.data = nullptr;
    }
}

void PlayAudioClip( unsigned clipIndex )
{
    if (!gAudioDevice.running.load())
    {
        return;
    }

    if (clipIndex == 0 || clipIndex >= MaxAudioClipsInternal)
    {
        tePrint( "PlayAudioClip got an invalid clip index %u!\n", clipIndex );
        return;
    }

    const AudioClipInternal& clip = audioClipInternals[ clipIndex ];

    if (!clip.data || clip.frameCount <= 0 || clip.sampleRate <= 0)
    {
        tePrint( "PlayAudioClip tried to play a clip that is not loaded: %s\n", clip.wavFile.path );
        return;
    }

    for (unsigned i = 0; i < MaxVoices; ++i)
    {
        int expected = VoiceFree;

        if (gVoices[ i ].state.compare_exchange_strong( expected, VoiceClaimed ))
        {
            gVoices[ i ].clipIndex = clipIndex;
            gVoices[ i ].position = 0;
            gVoices[ i ].rateRatio = double( clip.sampleRate ) / double( MixSampleRate );

            // Publishing the state last hands the slot over with the fields above already visible to the mixer thread.
            gVoices[ i ].state.store( VoiceActive );
            return;
        }
    }

    tePrint( "PlayAudioClip ran out of voices, %s was dropped.\n", clip.wavFile.path );
}

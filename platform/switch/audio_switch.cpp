// SPDX-License-Identifier: GPL-3.0-or-later
// Nintendo Switch libnx audren (hardware DSP) audio backend for Red Alert 2.
// Passes RA2's native sample rate (e.g. 44100 Hz or 22050 Hz) directly to an
// audren stereo PCM16 voice so the Switch Audio DSP performs hardware
// resampling to 48 kHz with zero software resampling overhead or sample drops.
#include "audio_switch.hpp"

#include <switch.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace ra2switch {

namespace {
constexpr int kNumChannels   = 2;
constexpr int kNumBufs       = 4;
constexpr int kFramesPerBuf  = 1024; // ~23.2 ms at 44.1 kHz (4 slots = ~93 ms ring)
constexpr size_t kSlotBytes  = (size_t)kFramesPerBuf * kNumChannels * sizeof(int16_t); // 4096 B
constexpr size_t kPoolBytes  = ((kSlotBytes * kNumBufs) + 0xFFFu) & ~0xFFFu;          // 16384 B

std::atomic<bool> g_running{false};
std::atomic<bool> g_paused{false};
std::thread *g_thread = nullptr;
int g_in_rate = 44100;
void (*g_mix)(short *out, int frames) = nullptr;

void audio_thread_func()
{
    static const AudioRendererConfig kConfig = {
        .output_rate     = AudioRendererOutputRate_48kHz,
        .num_voices      = 4,
        .num_effects     = 0,
        .num_sinks       = 1,
        .num_mix_objs    = 1,
        .num_mix_buffers = 2,
    };

    Result rc = audrenInitialize(&kConfig);
    if (R_FAILED(rc)) {
        fprintf(stderr, "audio_switch: audrenInitialize failed: 0x%x\n", rc);
        printf("audio_switch: audrenInitialize failed: 0x%x\n", rc);
        return;
    }

    AudioDriver drv = {};
    rc = audrvCreate(&drv, &kConfig, 2);
    if (R_FAILED(rc)) {
        fprintf(stderr, "audio_switch: audrvCreate failed: 0x%x\n", rc);
        printf("audio_switch: audrvCreate failed: 0x%x\n", rc);
        audrenExit();
        return;
    }

    void *mempool = aligned_alloc(0x1000, kPoolBytes);
    if (!mempool) {
        fprintf(stderr, "audio_switch: failed to allocate %zu byte audren mempool\n", kPoolBytes);
        audrvClose(&drv);
        audrenExit();
        return;
    }
    memset(mempool, 0, kPoolBytes);
    armDCacheFlush(mempool, kPoolBytes);

    int mpid = audrvMemPoolAdd(&drv, mempool, kPoolBytes);
    audrvMemPoolAttach(&drv, mpid);

    static const u8 kSinkChannels[2] = { 0, 1 };
    audrvDeviceSinkAdd(&drv, AUDREN_DEFAULT_DEVICE_NAME, 2, kSinkChannels);

    rc = audrvUpdate(&drv);
    if (R_FAILED(rc)) {
        fprintf(stderr, "audio_switch: initial audrvUpdate failed: 0x%x\n", rc);
    }

    rc = audrenStartAudioRenderer();
    if (R_FAILED(rc)) {
        fprintf(stderr, "audio_switch: audrenStartAudioRenderer failed: 0x%x\n", rc);
        audrvClose(&drv);
        audrenExit();
        free(mempool);
        return;
    }

    // Configure stereo PCM16 voice at RA2's native rate; Switch Audio DSP resamples to 48 kHz in hardware.
    audrvVoiceInit(&drv, 0, kNumChannels, PcmFormat_Int16, g_in_rate);
    audrvVoiceSetDestinationMix(&drv, 0, AUDREN_FINAL_MIX_ID);
    audrvVoiceSetMixFactor(&drv, 0, 1.0f, 0, 0);
    audrvVoiceSetMixFactor(&drv, 0, 0.0f, 0, 1);
    audrvVoiceSetMixFactor(&drv, 0, 0.0f, 1, 0);
    audrvVoiceSetMixFactor(&drv, 0, 1.0f, 1, 1);
    audrvVoiceSetVolume(&drv, 0, 1.0f);
    audrvVoiceStart(&drv, 0);

    AudioDriverWaveBuf wavebufs[kNumBufs] = {};
    for (int i = 0; i < kNumBufs; ++i) {
        wavebufs[i].data_raw = mempool;
        wavebufs[i].size = kPoolBytes;
        wavebufs[i].start_sample_offset = i * kFramesPerBuf;
        wavebufs[i].end_sample_offset = (i + 1) * kFramesPerBuf;
        wavebufs[i].is_looping = false;
    }

    bool logged_audio_active = false;
    bool last_paused = false;

    while (g_running.load(std::memory_order_relaxed)) {
        bool paused = g_paused.load(std::memory_order_relaxed);
        if (paused != last_paused) {
            audrvVoiceSetPaused(&drv, 0, paused);
            last_paused = paused;
        }

        for (int i = 0; i < kNumBufs; ++i) {
            if (wavebufs[i].state == AudioDriverWaveBufState_Free ||
                wavebufs[i].state == AudioDriverWaveBufState_Done) {
                int16_t *slot = (int16_t *)((uint8_t *)mempool + (size_t)i * kSlotBytes);
                if (paused || !g_mix) {
                    memset(slot, 0, kSlotBytes);
                } else {
                    g_mix(slot, kFramesPerBuf);
                    if (!logged_audio_active) {
                        int peak = 0;
                        for (int s = 0; s < kFramesPerBuf * kNumChannels; ++s) {
                            int v = slot[s] < 0 ? -slot[s] : slot[s];
                            if (v > peak) peak = v;
                        }
                        if (peak > 64) {
                            logged_audio_active = true;
                            fprintf(stderr, "audio_switch: audren live PCM detected (peak=%d, rate=%d Hz -> 48000 Hz HW DSP)\n",
                                    peak, g_in_rate);
                            printf("audio_switch: audren live PCM detected (peak=%d, rate=%d Hz -> 48000 Hz HW DSP)\n",
                                   peak, g_in_rate);
                        }
                    }
                }
                armDCacheFlush(slot, kSlotBytes);
                audrvVoiceAddWaveBuf(&drv, 0, &wavebufs[i]);
            }
        }

        audrvUpdate(&drv);
        audrenWaitFrame();
    }

    audrvVoiceStop(&drv, 0);
    audrvUpdate(&drv);
    audrvMemPoolDetach(&drv, mpid);
    audrvUpdate(&drv);
    audrvClose(&drv);
    audrenExit();
    free(mempool);
}
}  // namespace

bool audio_open(int rate, void (*mix)(short *out, int frames))
{
    audio_close();
    if (!mix || rate <= 0) return false;
    g_in_rate = rate;
    g_mix = mix;
    g_paused.store(false);
    g_running.store(true);
    g_thread = new std::thread(audio_thread_func);
    fprintf(stderr, "audio_switch: opened audren (%d Hz -> 48000 Hz HW DSP, 4x%d frames)\n",
            rate, kFramesPerBuf);
    printf("audio_switch: opened audren (%d Hz -> 48000 Hz HW DSP, 4x%d frames)\n",
           rate, kFramesPerBuf);
    return true;
}

void audio_set_paused(bool paused)
{
    g_paused.store(paused, std::memory_order_relaxed);
}

void audio_close()
{
    if (!g_running.exchange(false)) return;
    if (g_thread) {
        if (g_thread->joinable()) g_thread->join();
        delete g_thread;
        g_thread = nullptr;
    }
    g_mix = nullptr;
}

}  // namespace ra2switch

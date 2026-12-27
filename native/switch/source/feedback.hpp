#pragma once
#include <switch.h>
#include <atomic>
#include <cmath>
#include <thread>

// One short, non-looping stereo click. Never wait for the output queue on the UI thread.
class MenuFeedback {
    alignas(4096) inline static s16 samples[2048]{};
    AudioOutBuffer buffer{nullptr, samples, sizeof(samples), sizeof(samples), 0};
    bool audio = false, queued = false;
    std::thread pulse;
    std::atomic<bool> vibrating{false};

    void click() {
        if (!audio) {
            if (R_FAILED(audoutInitialize())) return;
            if (R_FAILED(audoutStartAudioOut())) { audoutExit(); return; }
            audio = true;
            for (int i = 0; i < 1024; ++i) {
                double t = i / 48000.0;
                samples[2*i] = samples[2*i+1] = s16(6900 * std::exp(-310*t) *
                    (std::sin(6100*t) + 0.32*std::sin(14000*t)));
            }
        }
        if (queued) {
            AudioOutBuffer* released = nullptr;
            u32 count = 0;
            if (R_FAILED(audoutGetReleasedAudioOutBuffer(&released, &count)) || !count) return;
        }
        queued = R_SUCCEEDED(audoutAppendAudioOutBuffer(&buffer));
    }
    void buzz(const PadState& pad) {
        if (vibrating || !padIsConnected(&pad)) return;
        auto style = padGetStyleSet(&pad);
        auto id = padIsHandheld(&pad) ? HidNpadIdType_Handheld : HidNpadIdType_No1;
        auto kind = padIsHandheld(&pad) ? HidNpadStyleTag_NpadHandheld :
            (style & HidNpadStyleTag_NpadJoyDual) ? HidNpadStyleTag_NpadJoyDual :
            (style & HidNpadStyleTag_NpadJoyLeft) ? HidNpadStyleTag_NpadJoyLeft :
            (style & HidNpadStyleTag_NpadJoyRight) ? HidNpadStyleTag_NpadJoyRight :
            HidNpadStyleTag_NpadFullKey;
        if (!(style & kind)) return;
        if (pulse.joinable()) pulse.join();
        vibrating = true;
        // A system keyboard or network call may block the menu before the next frame.
        pulse = std::thread([this, id, kind] {
            HidVibrationDeviceHandle handles[2]{};
            int n = (kind == HidNpadStyleTag_NpadJoyLeft || kind == HidNpadStyleTag_NpadJoyRight) ? 1 : 2;
            if (R_SUCCEEDED(hidInitializeVibrationDevices(handles, n, id, kind))) {
                HidVibrationValue on[2]{{0.10f,160,0.18f,320},{0.10f,160,0.18f,320}};
                HidVibrationValue off[2]{{0,160,0,320},{0,160,0,320}};
                hidSendVibrationValues(handles, on, n);
                svcSleepThread(35000000);
                hidSendVibrationValues(handles, off, n);
            }
            vibrating = false;
        });
    }
public:
    void play(const PadState& pad, bool sound, bool rumble) {
        if (sound) click();
        if (rumble) buzz(pad);
    }
    ~MenuFeedback() {
        if (pulse.joinable()) pulse.join();
        if (audio) { audoutStopAudioOut(); audoutExit(); }
    }
};

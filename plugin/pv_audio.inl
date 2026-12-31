// How loud the low notes of what the PC is playing are right now, so that the vibration of a shot can follow the sound of
// the gun. Only a level is measured (WASAPI loopback of the default output, so the headset's); no sound is kept or sent.
std::atomic<float> SOUND{ 0.0f };

void hear_loop() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (;;) {
        IMMDeviceEnumerator* devs = nullptr;
        IMMDevice* dev = nullptr;
        IAudioClient* client = nullptr;
        IAudioCaptureClient* cap = nullptr;
        WAVEFORMATEX* f = nullptr;
        LPWSTR id = nullptr;
        const auto default_changed = [&]() {             // e.g. the headset connected after the game started
            IMMDevice* now = nullptr;
            LPWSTR now_id = nullptr;
            const bool changed = SUCCEEDED(devs->GetDefaultAudioEndpoint(eRender, eConsole, &now)) && SUCCEEDED(now->GetId(&now_id))
                                 && wcscmp(now_id, id) != 0;
            if (now_id) CoTaskMemFree(now_id);
            if (now) now->Release();
            return changed;
        };
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                       reinterpret_cast<void**>(&devs)))
            && SUCCEEDED(devs->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && SUCCEEDED(dev->GetId(&id))
            && SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client)))
            && SUCCEEDED(client->GetMixFormat(&f)) && f->wBitsPerSample == 32          // the shared mix is float
            && SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, f, nullptr))
            && SUCCEEDED(client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&cap)))
            && SUCCEEDED(client->Start())) {
            const double pass = 1 - std::exp(-2 * 3.14159265358979 * 250 / f->nSamplesPerSec);   // keep below 250 Hz
            const double fade = std::exp(-1 / (f->nSamplesPerSec * 0.025));
            double low = 0, level = 0;
            ULONGLONG heard = GetTickCount64(), checked = heard;
            for (;;) {
                UINT32 next = 0;
                if (FAILED(cap->GetNextPacketSize(&next))) break;
                while (next > 0) {
                    BYTE* data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    if (FAILED(cap->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
                    const float* x = reinterpret_cast<const float*>(data);
                    for (UINT32 i = 0; i < frames; ++i) {
                        const double v = (flags & AUDCLNT_BUFFERFLAGS_SILENT) ? 0.0 : x[i * f->nChannels];
                        low += pass * (v - low);
                        level = std::max(std::fabs(low), level * fade);
                    }
                    cap->ReleaseBuffer(frames);
                    SOUND.store(static_cast<float>(level));
                    heard = GetTickCount64();
                    if (FAILED(cap->GetNextPacketSize(&next))) break;
                }
                const ULONGLONG t = GetTickCount64();
                if (t - heard > 60) level = low = 0, SOUND.store(0.0f);       // nothing playing: nothing is delivered
                if (t - checked > 3000) {
                    checked = t;
                    if (default_changed()) break;
                }
                Sleep(5);
            }
            client->Stop();
        }
        SOUND.store(0.0f);
        if (f) CoTaskMemFree(f);
        if (id) CoTaskMemFree(id);
        if (cap) cap->Release();
        if (client) client->Release();
        if (dev) dev->Release();
        if (devs) devs->Release();
        Sleep(2000);
    }
}

void start_listening() {
    static std::once_flag once;
    std::call_once(once, [] {
        HMODULE pin = nullptr;                  // the thread runs this code until the game closes
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&hear_loop), &pin);
        std::thread(hear_loop).detach();
    });
}

// sound_level() -> 0..1, the level of the low notes now. The first call starts the listening.
int l_sound_level(lua_State* L) {
    start_listening();
    lua_pushnumber(L, SOUND.load());
    return 1;
}

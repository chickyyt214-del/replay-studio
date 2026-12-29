#pragma once
#include <Geode/Geode.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>

// Voiceover kept in memory (Windows only, max 3 minutes)
struct Mic {
    FMOD::Sound* sound = nullptr;
    FMOD::Channel* channel = nullptr;
    bool recording = false;
    double start = 0, length = 0;
    int rate = 48000;

    static Mic& get() { static Mic mic; return mic; }

    void halt() {
        if (channel) channel->stop();
        channel = nullptr;
    }
    bool record(double at) {
#ifdef GEODE_IS_WINDOWS
        auto system = FMODAudioEngine::sharedEngine()->m_system;
        int drivers = 0, connected = 0, channels = 1;
        system->getRecordNumDrivers(&drivers, &connected);
        if (connected < 1) return false;
        clear();
        system->getRecordDriverInfo(0, nullptr, 0, nullptr, &rate, nullptr, &channels, nullptr);
        FMOD_CREATESOUNDEXINFO info{};
        info.cbsize = sizeof(info);
        info.numchannels = channels;
        info.defaultfrequency = rate;
        info.format = FMOD_SOUND_FORMAT_PCM16;
        info.length = rate * channels * 2 * 180;
        if (system->createSound(nullptr, FMOD_OPENUSER | FMOD_LOOP_OFF, &info, &sound) != FMOD_OK) return false;
        if (system->recordStart(0, sound, false) != FMOD_OK) return false;
        start = at;
        recording = true;
        return true;
#else
        return false;
#endif
    }
    void stop() {
#ifdef GEODE_IS_WINDOWS
        if (!recording) return;
        auto system = FMODAudioEngine::sharedEngine()->m_system;
        unsigned int position = 0;
        bool on = false;
        system->isRecording(0, &on);
        system->getRecordPosition(0, &position);
        system->recordStop(0);
        length = on ? static_cast<double>(position) / rate : 180.0;
        recording = false;
#endif
    }
    void sync(double time, bool playing, float speed) {
        bool want = sound && !recording && playing && time >= start && time < start + length;
        if (!want) return halt();
        if (!channel) {
            auto system = FMODAudioEngine::sharedEngine()->m_system;
            if (system->playSound(sound, nullptr, true, &channel) != FMOD_OK) return;
            channel->setPosition(static_cast<unsigned>((time - start) * 1000), FMOD_TIMEUNIT_MS);
            channel->setPaused(false);
        }
        channel->setPitch(speed);
    }
    void clear() {
        halt();
        stop();
        if (sound) sound->release();
        sound = nullptr;
        length = 0;
    }
};

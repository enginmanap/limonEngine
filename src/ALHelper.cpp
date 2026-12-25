//
// Created by engin on 11.07.2018.
//

#include "ALHelper.h"
#include "Assets/SoundAsset.h"

#define DR_WAV_IMPLEMENTATION
#include "../libs/dr_wav.h"

#include <stdio.h>
#include <sys/types.h>
#include <iostream>

ALHelper::ALHelper() {
    dev = alcOpenDevice(NULL);
    if(!dev) {
        throw("Audio device setup failed!");
    }
    ctx = alcCreateContext(dev, NULL);
    alcMakeContextCurrent(ctx);

    alDopplerFactor(0.5);
    applyDistanceModel(distanceModel);//the audio thread doesn't run yet

    if(!ctx) {
        throw("Audio context setup failed!");
    }
    lastFadeSampleTime = (uint32_t)SDL3Helper::getTicks();
    soundThread = new SDL2MultiThreading::InternalThread("soundManager",
        [this]() { soundManager(); });
    soundThread->run();
}

void ALHelper::applyCommands() {
    std::vector<Command> commandsToApply;
    commandLock.lock();
    commandsToApply.swap(commands);
    commandLock.unlock();
    for (Command &command : commandsToApply) {
        switch (command.type) {
            case Command::Type::PLAY:
                if(startPlay(command.sound)) {
                    playingSounds[command.soundID] = std::move(command.sound);
                } else {
                    endedSounds.push_back(command.soundID);
                }
                break;
            case Command::Type::STOP:               applyStop(command.soundID); break;
            case Command::Type::PAUSE:              applyPause(command.soundID); break;
            case Command::Type::RESUME:             applyResume(command.soundID); break;
            case Command::Type::SET_GAIN:           applyGain(command.soundID, command.gain); break;
            case Command::Type::FADE_GAIN:          applyFadeGain(command.soundID, command.gain, command.seconds, command.stopAtEnd); break;
            case Command::Type::SET_LOOPED:         applyLooped(command.soundID, command.looped); break;
            case Command::Type::SET_DISTANCES:      applyDistances(command.soundID, command.referenceDistance, command.maxDistance); break;
            case Command::Type::SET_CHANNEL:        applyChannel(command.soundID, command.channel); break;
            case Command::Type::SET_POSITION:       applySourcePosition(command.soundID, command.isPositionRelative, command.position); break;
            case Command::Type::SET_CHANNEL_GAIN:   applyChannelGain(command.channel, command.gain); break;
            case Command::Type::SET_DISTANCE_MODEL: applyDistanceModel(command.distanceModel); break;
            case Command::Type::SET_LISTENER:       applyListenerPositionAndOrientation(command.position, command.front, command.up); break;
            case Command::Type::PAUSE_ALL:
                allPaused = true;
                for (auto iterator = playingSounds.begin(); iterator != playingSounds.end();++iterator) {
                    alSourcePause(iterator->second->source);
                }
                break;
            case Command::Type::RESUME_ALL:
                allPaused = false;
                for (auto iterator = playingSounds.begin(); iterator != playingSounds.end();++iterator) {
                    if(!iterator->second->paused) {
                        playSource(*iterator->second);
                    }
                }
                break;
            case Command::Type::QUIT:
                running = false;
                return;
        }
    }
}

int ALHelper::soundManager() {
    while(true) {
        applyCommands();
        if(!running) {
            break;
        }
        //we sample the deltaMs here so if sound is fading out and pause is called, it will not corrupt
        uint32_t now = (uint32_t)SDL3Helper::getTicks();
        float deltaMs = (float)(now - lastFadeSampleTime);
        lastFadeSampleTime = now;
        if(!allPaused) {
            for (auto iterator = playingSounds.begin(); iterator != playingSounds.end();) {
                std::unique_ptr<PlayingSound> &temp = (*iterator).second;
                if(temp->paused || updateSound(temp, deltaMs)) {//a paused one can look finished, its source may have never started or ran out right before the pause
                    ++iterator;
                } else {
                    endedSounds.push_back(temp->soundID);
                    iterator = playingSounds.erase(iterator);
                }
            }
        }
        if(!endedSounds.empty()) {
            commandLock.lock();
            finishedSounds.insert(finishedSounds.end(), endedSounds.begin(), endedSounds.end());
            commandLock.unlock();
            endedSounds.clear();
        }
        commandSignal.waitFor(10);//a command ends the wait, buffers and fades need a turn without one too
    }
    return 0;
}

bool ALHelper::updateSound(std::unique_ptr<PlayingSound> &temp, float deltaMs) {
    if (temp->isFinished()) {
        if (!temp->looped) {
            return false;
        }
        alSourceStop(temp->source);
        ALuint buffers[NUM_BUFFERS];
        ALint val;

        alGetSourcei(temp->source, AL_BUFFERS_PROCESSED, &val);
        alSourceUnqueueBuffers(temp->source, val, buffers);
        logError("Loop audio unqueue");

        temp->sampleCountToPlay = temp->asset->getSampleCount();
        temp->nextDataToBuffer = temp->asset->getSoundData();

        for (uint32_t i = 0; i < NUM_BUFFERS; ++i) {
            queueNextData(temp, temp->buffers[i]);
        }
        alSourcePlay(temp->source);
        return true;
    }
    if(temp->fadeDurationMs > 0.0f) {
        temp->fadeElapsedMs += deltaMs;
        float t = temp->fadeElapsedMs / temp->fadeDurationMs;
        if(t >= 1.0f) {
            t = 1.0f;
        }
        temp->gain = temp->fadeFrom + (temp->fadeTarget - temp->fadeFrom) * t;
        applyEffectiveGain(*temp);
        if(t >= 1.0f) {
            temp->fadeDurationMs = 0.0f;
            if(temp->stopAtFadeEnd) {
                return false;
            }
        }
    }
    refreshBuffers(temp);
    return true;
}

void ALHelper::applyStop(uint32_t soundID) {
    playingSounds.erase(soundID);//its destructor stops the source
}

void ALHelper::applyPause(uint32_t soundID) {
    PlayingSound* sound = findSound(soundID);
    if(sound != nullptr) {
        alSourcePause(sound->source);
        sound->paused = true;
        logError("Pause source");
    }
}

void ALHelper::applyResume(uint32_t soundID) {
    PlayingSound* sound = findSound(soundID);
    if(sound != nullptr) {
        if(!allPaused) {//otherwise resumePlay plays it
            playSource(*sound);
        }
        sound->paused = false;
        logError("Resume source");
    }
}

void ALHelper::playSource(const PlayingSound &sound) {
    ALint state;
    alGetSourcei(sound.source, AL_SOURCE_STATE, &state);
    if(state == AL_PAUSED || state == AL_INITIAL) {//play on a playing source starts it again from the beginning, on one that ran out too
        alSourcePlay(sound.source);
    }
}

uint32_t ALHelper::play(std::shared_ptr<SoundAsset> soundAsset, bool looped, float gain, float referenceDistance,
                        float maxDistance, LimonTypes::AudioChannel channel, float fadeInSeconds) {
    uint32_t id = getNextRequestID();
    auto sound = std::unique_ptr<PlayingSound>(new PlayingSound(id));
    sound->asset = soundAsset;
    sound->looped = looped;
    sound->channel = channel;
    sound->referenceDistance = referenceDistance;
    sound->maxDistance = maxDistance;
    if(fadeInSeconds > 0.0f) {
        //start silent and let the audio thread ramp up to the requested gain
        sound->gain = 0.0f;
        sound->fadeFrom = 0.0f;
        sound->fadeTarget = gain;
        sound->fadeElapsedMs = 0.0f;
        sound->fadeDurationMs = fadeInSeconds * 1000.0f;
    } else {
        sound->gain = gain;
    }

    Command command(Command::Type::PLAY, id);
    command.sound = std::move(sound);
    activeSounds.insert(id);
    sendCommand(std::move(command));
    return id;
}

bool ALHelper::startPlay(std::unique_ptr<PlayingSound> &sound) {

    alGenSources(1, &sound->source);
    if(alGetError() != AL_NO_ERROR) {//OpenAL has 256 by default
        std::cerr << "Audio source creation failed, too many sounds are playing!" << std::endl;
        sound->source = 0;
        return false;
    }
    alGenBuffers(NUM_BUFFERS, sound->buffers);

    applyEffectiveGain(*sound);
    alSourcef(sound->source, AL_REFERENCE_DISTANCE, sound->referenceDistance);
    alSourcef(sound->source, AL_MAX_DISTANCE, sound->maxDistance);

    if (sound->isPositionRelative) {
        alSourcei(sound->source, AL_SOURCE_RELATIVE, AL_TRUE);
    } else {
        alSourcei(sound->source, AL_SOURCE_RELATIVE, AL_FALSE);
    }

    alSource3f(sound->source, AL_POSITION, sound->position.x, sound->position.y, sound->position.z);

    if(logError("Audio source setup")) {
        return false;
    }

    sound->format = to_al_format(sound->asset->getChannels(), 16);

    sound->nextDataToBuffer = sound->asset->getSoundData();
    sound->sampleCountToPlay = sound->asset->getSampleCount();
    for (uint32_t i = 0; i < NUM_BUFFERS; ++i) {
        queueNextData(sound, sound->buffers[i]);
    }

    if(!allPaused) {//resumePlay plays it
        alSourcePlay(sound->source);
    }
    if(logError("Start sound playback")) {
        return false;
    }

    return true;
}


void ALHelper::refreshBuffers(std::unique_ptr<ALHelper::PlayingSound> &sound) {
    ALuint buffer;
    ALint val = 0;

//        Check if OpenAL is done with any of the queued buffers
    alGetSourcei(sound->source, AL_BUFFERS_PROCESSED, &val);
//        For each processed buffer...
    while (val-- > 0) {
//            Read the next chunk of decoded data from the stream
//            Pop the oldest queued buffer from the source, fill it with the new data, then requeue it
        alSourceUnqueueBuffers(sound->source, 1, &buffer);
        if(sound->sampleCountToPlay > 0) {
            queueNextData(sound, buffer);
        }
    }
    logError("Refill source");
}

void ALHelper::queueNextData(std::unique_ptr<PlayingSound> &sound, ALuint buffer) {
    uint32_t currentPlaySize = std::min((uint64_t) sound->sampleCountToPlay, (uint64_t) BUFFER_ELEMENT_COUNT);
    alBufferData(buffer, sound->format, sound->nextDataToBuffer, currentPlaySize * sizeof(int16_t), sound->asset->getSampleRate());
    alSourceQueueBuffers(sound->source, 1, &buffer);
    logError("Queue sound data");
    sound->sampleCountToPlay = sound->sampleCountToPlay - currentPlaySize;
    sound->nextDataToBuffer = sound->nextDataToBuffer + currentPlaySize;
}

bool ALHelper::logError(const char* operation) {
    ALenum error = alGetError();
    if(error == AL_NO_ERROR) {
        return false;
    }
    std::cerr << operation << " failed! " << getErrorString(error) << std::endl;
    return true;
}

bool ALHelper::PlayingSound::isFinished() {
    ALint source_state;
    alGetSourcei(source, AL_SOURCE_STATE, &source_state);
    ALenum error;
    if ((error = alGetError()) != AL_NO_ERROR) {
        std::cerr << "Error checking is finished! " << alGetString(error) << std::endl;
    }
    return !(source_state == AL_PLAYING || source_state == AL_PAUSED);
}

ALHelper::PlayingSound::~PlayingSound() {
    if(source != 0) { //if 0 it means the source couldn't be created
        alSourceStop(source);
        alSourcei(source, AL_BUFFER, 0);//takes all buffers out, one that never played has none processed to unqueue
        alDeleteBuffers(NUM_BUFFERS, buffers);
        logError("Delete sound buffers");

        alDeleteSources(1, &source);
        logError("Delete sound source");
    }

}

ALHelper::~ALHelper() {
    sendCommand(Command(Command::Type::QUIT));
    delete soundThread;

    playingSounds.clear(); //must run while ctx is still current
    commands.clear();

    dev = alcGetContextsDevice(ctx);
    alcMakeContextCurrent(NULL);
    alcDestroyContext(ctx);
    alcCloseDevice(dev);

}

void ALHelper::applyEffectiveGain(PlayingSound &sound) {
    float effective = sound.gain * channelGain[(size_t)sound.channel];
    if(sound.channel != LimonTypes::AudioChannel::MASTER) {
        effective *= channelGain[(size_t)LimonTypes::AudioChannel::MASTER];
    }
    alSourcef(sound.source, AL_GAIN, effective);
}

void ALHelper::applyFadeGain(uint32_t soundID, float targetGain, float seconds, bool stopAtEnd) {
    PlayingSound* sound = findSound(soundID);
    if(sound == nullptr) {
        return;
    }
    if(seconds <= 0.0f) {
        if(stopAtEnd && targetGain <= 0.0f) {
            endedSounds.push_back(soundID);
            playingSounds.erase(soundID);
            return;
        }
        sound->gain = targetGain;
        sound->fadeDurationMs = 0.0f;
        applyEffectiveGain(*sound);
    } else {
        sound->fadeFrom = sound->gain;
        sound->fadeTarget = targetGain;
        sound->fadeElapsedMs = 0.0f;
        sound->fadeDurationMs = seconds * 1000.0f;
        sound->stopAtFadeEnd = stopAtEnd;
    }
}

void ALHelper::applyChannelGain(LimonTypes::AudioChannel channel, float gain) {
    channelGain[(size_t)channel] = gain;
    for (auto& entry : playingSounds) {
        if(channel == LimonTypes::AudioChannel::MASTER || entry.second->channel == channel) {
            applyEffectiveGain(*entry.second);
        }
    }
}

void ALHelper::applyLooped(uint32_t soundID, bool looped) {
    PlayingSound* sound = findSound(soundID);
    if(sound != nullptr) {
        sound->looped = looped;
    }
}

ALHelper::PlayingSound* ALHelper::findSound(uint32_t soundID) {
    std::unordered_map<uint32_t, std::unique_ptr<PlayingSound>>::iterator playing = playingSounds.find(soundID);
    if(playing != playingSounds.end()) {
        return playing->second.get();
    }
    return nullptr;//ended while the command was on its way
}

void ALHelper::applyDistances(uint32_t soundID, float referenceDistance, float maxDistance) {
    PlayingSound* sound = findSound(soundID);
    if(sound != nullptr) {
        sound->referenceDistance = referenceDistance;
        sound->maxDistance = maxDistance;
        alSourcef(sound->source, AL_REFERENCE_DISTANCE, referenceDistance);
        alSourcef(sound->source, AL_MAX_DISTANCE, maxDistance);
    }
}

void ALHelper::applyChannel(uint32_t soundID, LimonTypes::AudioChannel channel) {
    PlayingSound* sound = findSound(soundID);
    if(sound != nullptr) {
        sound->channel = channel;
        applyEffectiveGain(*sound);
    }
}

//main thread from here, these only send what the apply methods do

void ALHelper::sendCommand(Command command) {
    commandLock.lock();
    const bool isFirst = commands.empty();
    commands.push_back(std::move(command));
    commandLock.unlock();
    if(isFirst) {//the audio thread takes all of them at once
        commandSignal.signal();
    }
}

bool ALHelper::stop(uint32_t soundID) {
    if(!isPlaying(soundID)) {
        return false;
    }
    activeSounds.erase(soundID);
    sendCommand(Command(Command::Type::STOP, soundID));
    return true;
}

bool ALHelper::pause(uint32_t soundID) {
    if(!isPlaying(soundID)) {
        return false;
    }
    sendCommand(Command(Command::Type::PAUSE, soundID));
    return true;
}

bool ALHelper::resume(uint32_t soundID) {
    if(!isPlaying(soundID)) {
        return false;
    }
    sendCommand(Command(Command::Type::RESUME, soundID));
    return true;
}

bool ALHelper::changeGain(uint32_t soundID, float gain) {
    if(!isPlaying(soundID)) {
        return false;
    }
    Command command(Command::Type::SET_GAIN, soundID);
    command.gain = gain;
    sendCommand(std::move(command));
    return true;
}

void ALHelper::fadeGain(uint32_t soundID, float targetGain, float seconds, bool stopAtEnd) {
    Command command(Command::Type::FADE_GAIN, soundID);
    command.gain = targetGain;
    command.seconds = seconds;
    command.stopAtEnd = stopAtEnd;
    sendCommand(std::move(command));
}

void ALHelper::setChannelGain(LimonTypes::AudioChannel channel, float gain) {
    requestedChannelGain[(size_t)channel] = gain;
    Command command(Command::Type::SET_CHANNEL_GAIN);
    command.channel = channel;
    command.gain = gain;
    sendCommand(std::move(command));
}

bool ALHelper::setLooped(uint32_t soundID, bool looped) {
    if(!isPlaying(soundID)) {
        return false;
    }
    Command command(Command::Type::SET_LOOPED, soundID);
    command.looped = looped;
    sendCommand(std::move(command));
    return true;
}

bool ALHelper::setDistances(uint32_t soundID, float referenceDistance, float maxDistance) {
    if(!isPlaying(soundID)) {
        return false;
    }
    Command command(Command::Type::SET_DISTANCES, soundID);
    command.referenceDistance = referenceDistance;
    command.maxDistance = maxDistance;
    sendCommand(std::move(command));
    return true;
}

bool ALHelper::setChannel(uint32_t soundID, LimonTypes::AudioChannel channel) {
    if(!isPlaying(soundID)) {
        return false;
    }
    Command command(Command::Type::SET_CHANNEL, soundID);
    command.channel = channel;
    sendCommand(std::move(command));
    return true;
}

void ALHelper::setSourcePosition(uint32_t soundID, bool isCameraRelative, const glm::vec3 &soundPosition) {
    Command command(Command::Type::SET_POSITION, soundID);
    command.isPositionRelative = isCameraRelative;
    command.position = soundPosition;
    sendCommand(std::move(command));
}

void ALHelper::setDistanceModel(DistanceModel model) {
    distanceModel = model;
    Command command(Command::Type::SET_DISTANCE_MODEL);
    command.distanceModel = model;
    sendCommand(std::move(command));
}

void ALHelper::setListenerPositionAndOrientation(const glm::vec3 &position, const glm::vec3 &front, const glm::vec3 &up) {
    Command command(Command::Type::SET_LISTENER);
    command.position = position;
    command.front = front;
    command.up = up;
    sendCommand(std::move(command));
}

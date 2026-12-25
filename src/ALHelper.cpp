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
            case Command::Type::PLAY:               playRequests.push_back(std::move(command.sound)); break;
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
                paused = true;
                resumed = false;//both can come in one go, the last one counts
                break;
            case Command::Type::RESUME_ALL:
                resumed = true;
                if(running) {
                    paused = false;//the pause before it wasn't applied yet
                }
                break;
            case Command::Type::QUIT:
                running = false;
                paused = false;
                return;
        }
    }
}

int ALHelper::soundManager() {
    std::vector<uint32_t> endedSounds;
    while(true) {
        applyCommands();
        if(!running && !paused) {
            break;
        }
        //we sample the deltaMs here so if sound is fading out and pause is called, it will not corrupt
        uint32_t now = (uint32_t)SDL3Helper::getTicks();
        float deltaMs = (float)(now - lastFadeSampleTime);
        lastFadeSampleTime = now;
        if(paused && running) { //the first cycle after pause request
            for (auto iterator = playingSounds.begin(); iterator != playingSounds.end();++iterator) {
                alSourcePause(iterator->second->source);
            }
            running = false;
        } else if(resumed) {
            for (auto iterator = playingSounds.begin(); iterator != playingSounds.end();++iterator) {
                if(!iterator->second->stopped && !iterator->second->paused) {//don't start stopped sounds.
                    playSource(*iterator->second);
                }
            }
            running = true;
            paused = false;
            resumed = false;
        } else if(running) {
            if (playRequests.size() > 0) {
                for (size_t i = 0; i < playRequests.size(); ++i) {
                    std::unique_ptr<PlayingSound> &sound = playRequests.at(i);
                    if (startPlay(sound)) {
                        playingSounds[sound->soundID] = std::move(sound);
                    } else {
                        endedSounds.push_back(sound->soundID);
                    }
                }
                playRequests.clear();//moving should invalidate, so I don't remove one by one
            }
            for (auto iterator = playingSounds.begin(); iterator != playingSounds.end();) {
                std::unique_ptr<PlayingSound> &temp = (*iterator).second;
                if(temp->paused && !temp->stopped) {//it can look finished, its source may have never started or ran out right before the pause
                    ++iterator;
                    continue;
                }
                ALint state;
                alGetSourcei(temp->source, AL_SOURCE_STATE, &state);
                if(state == AL_STOPPED && !temp->looped) {
                    endedSounds.push_back(temp->soundID);
                    iterator = playingSounds.erase(iterator);
                } else if (temp->isFinished()) {
                    if (temp->looped) {
                        alSourceStop(temp->source);
                        ALuint buffers[NUM_BUFFERS];
                        ALint val;
                        ALenum error;

                        alGetSourcei(temp->source, AL_BUFFERS_PROCESSED, &val);
                        alSourceUnqueueBuffers(temp->source, val, buffers);
                        if ((error = alGetError()) != AL_NO_ERROR) {
                            std::cerr << "Loop audio buffer data failed!" << alGetString(error) << std::endl;
                        }

                        temp->sampleCountToPlay = temp->asset->getSampleCount();
                        temp->nextDataToBuffer = temp->asset->getSoundData();

                        for (uint32_t i = 0; i < NUM_BUFFERS; ++i) {
                            uint32_t currentPlaySize = std::min((uint64_t) temp->sampleCountToPlay,
                                                                (uint64_t) BUFFER_ELEMENT_COUNT);
                            temp->sampleCountToPlay = temp->sampleCountToPlay - currentPlaySize;
                            alBufferData(temp->buffers[i], temp->format, temp->nextDataToBuffer,
                                         currentPlaySize * sizeof(int16_t), temp->asset->getSampleRate());
                            temp->nextDataToBuffer = temp->nextDataToBuffer + currentPlaySize;
                            if ((error = alGetError()) != AL_NO_ERROR) {
                                std::cerr << "Loop audio buffer data failed!" << alGetString(error) << std::endl;
                            }
                        }
                        alSourceQueueBuffers(temp->source, NUM_BUFFERS, temp->buffers);
                        alSourcePlay(temp->source);
                        iterator++;
                    } else {//non looped finished sound
                        endedSounds.push_back(temp->soundID);
                        iterator = playingSounds.erase(iterator);


                    }
                } else {
                    // when world pauses, this thread doesn't pause, so we have to hold the sound
                    if(temp->fadeDurationMs > 0.0f && !temp->paused) {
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
                                temp->looped = false; //ensure the finished/erase path below picks it up
                                alSourceStop(temp->source);
                                temp->stopped = true;
                            }
                        }
                    }
                    refreshBuffers(temp);
                    ++iterator;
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

void ALHelper::applyStop(uint32_t soundID) {
    if(playingSounds.find(soundID) != playingSounds.end()) {
        std::unique_ptr<PlayingSound>& sound = playingSounds[soundID];
        sound->looped = false;
        alSourceStop(sound->source);
        sound->stopped = true;
        ALenum error;
        if ((error = alGetError()) != AL_NO_ERROR) {
            std::cerr << "Stop source failed! " << alGetString(error) << std::endl;
        }
    } else {
        for (auto request = playRequests.begin(); request != playRequests.end(); ++request) {
            if((*request)->soundID == soundID) {
                this->playRequests.erase(request);
                break;
            }
        }
    }
}

void ALHelper::applyPause(uint32_t soundID) {
    if(playingSounds.find(soundID) != playingSounds.end()) {
        std::unique_ptr<PlayingSound>& sound = playingSounds[soundID];
        alSourcePause(sound->source);
        sound->paused = true;
        ALenum error;
        if ((error = alGetError()) != AL_NO_ERROR) {
            std::cerr << "Pause source failed! " << alGetString(error) << std::endl;
        }
    } else {
        for (auto request = playRequests.begin(); request != playRequests.end(); ++request) {
            if((*request)->soundID == soundID) {
                (*request)->paused = true;
                break;
            }
        }
    }
}

void ALHelper::applyResume(uint32_t soundID) {
    if(playingSounds.find(soundID) != playingSounds.end()) {
        std::unique_ptr<PlayingSound>& sound = playingSounds[soundID];
        if(running) {//otherwise resumePlay plays it
            playSource(*sound);
        }
        sound->paused = false;
        ALenum error;
        if ((error = alGetError()) != AL_NO_ERROR) {
            std::cerr << "Pause source failed! " << alGetString(error) << std::endl;
        }
    } else {
        for (auto request = playRequests.begin(); request != playRequests.end(); ++request) {
            if((*request)->soundID == soundID) {
                (*request)->paused = false;
                break;
            }
        }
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

    ALenum error = alGetError();
    if(error != AL_NO_ERROR) {
        std::cerr << "Audio buffer setup failed!" << std::endl;
        return false;
    }

    sound->format = to_al_format(sound->asset->getChannels(), 16);

    sound->nextDataToBuffer = sound->asset->getSoundData();
    sound->sampleCountToPlay = sound->asset->getSampleCount();
    for (uint32_t i = 0; i < NUM_BUFFERS; ++i) {
        uint32_t currentPlaySize = std::min((uint64_t)sound->sampleCountToPlay, (uint64_t)BUFFER_ELEMENT_COUNT);
        sound->sampleCountToPlay = sound->sampleCountToPlay - currentPlaySize;

        alBufferData(sound->buffers[i], sound->format, sound->nextDataToBuffer, currentPlaySize * sizeof(int16_t), sound->asset->getSampleRate());
        sound->nextDataToBuffer = sound->nextDataToBuffer + currentPlaySize;
        ALenum error;
        if ((error = alGetError()) != AL_NO_ERROR) {
            std::cerr << "Audio buffer data failed with error " << alGetString(error) << std::endl;
        }
    }

    alSourceQueueBuffers(sound->source, NUM_BUFFERS, sound->buffers);
    if(!sound->paused) {
        alSourcePlay(sound->source);
    }
    if(alGetError() != AL_NO_ERROR) {
        std::cerr << "Error starting sound playback" << std::endl;

        return false;
    }

    return true;
}


bool ALHelper::refreshBuffers(std::unique_ptr<ALHelper::PlayingSound> &sound) {
        ALuint buffer;
        ALint val;

        ALenum error;
//        Check if OpenAL is done with any of the queued buffers
        alGetSourcei(sound->source, AL_BUFFERS_PROCESSED, &val);
        if (alGetError() != AL_NO_ERROR) {
            std::cerr << "Error getting buffer state" << std::endl;
            return 1;
        }
        if (val <= 0) {
            return true;
        }
//        For each processed buffer...
        while (val--) {
//            Read the next chunk of decoded data from the stream
//            Pop the oldest queued buffer from the source, fill it with the new data, then requeue it
            alSourceUnqueueBuffers(sound->source, 1, &buffer);
            uint32_t currentPlaySize = std::min((uint64_t) sound->sampleCountToPlay, (uint64_t) BUFFER_ELEMENT_COUNT);
            sound->sampleCountToPlay = sound->sampleCountToPlay - currentPlaySize;
            if(currentPlaySize > 0) {
                alBufferData(buffer, sound->format, sound->nextDataToBuffer, currentPlaySize * sizeof(int16_t),
                             sound->asset->getSampleRate());
                if ((error = alGetError()) != AL_NO_ERROR) {
                    std::cerr << "Error buffering alGenBuffers : " << alGetString(error) << std::endl;
                    return 1;
                }
                sound->nextDataToBuffer = sound->nextDataToBuffer + currentPlaySize;
                alSourceQueueBuffers(sound->source, 1, &buffer);
                if ((error = alGetError()) != AL_NO_ERROR) {
                    std::cerr << "Error source buffering : %s" << alGetString(error) << std::endl;
                    return 1;
                }
            }
        }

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
    if(source != 0) { //if 0 it means requested and removed before start playing
        alSourceStop(source);
        ALenum error;
        alSourcei(source, AL_BUFFER, 0);//takes all buffers out, one that never played has none processed to unqueue
        if ((error = alGetError()) != AL_NO_ERROR) {
            std::cerr << "Error taking buffers out of the source before delete! " << alGetString(error) << std::endl;
        }

        alDeleteBuffers(NUM_BUFFERS, buffers);
        if ((error = alGetError()) != AL_NO_ERROR) {
            std::cerr << "Error sound source delete buffer ! " << alGetString(error) << std::endl;
        }

        alDeleteSources(1, &source);
        if ((error = alGetError()) != AL_NO_ERROR) {
            std::cerr << "Error deleting the playing source! " << alGetString(error) << std::endl;
        }
    }

}

ALHelper::~ALHelper() {
    sendCommand(Command(Command::Type::QUIT));
    delete soundThread;

    playingSounds.clear(); //must run while ctx is still current
    playRequests.clear();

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
    auto it = playingSounds.find(soundID);
    if(it != playingSounds.end()) {
        PlayingSound& sound = *it->second;
        if(seconds <= 0.0f) {
            sound.gain = targetGain;
            sound.fadeDurationMs = 0.0f;
            applyEffectiveGain(sound);
            if(stopAtEnd && targetGain <= 0.0f) {
                sound.looped = false;
                alSourceStop(sound.source);
                sound.stopped = true;
            }
        } else {
            sound.fadeFrom = sound.gain;
            sound.fadeTarget = targetGain;
            sound.fadeElapsedMs = 0.0f;
            sound.fadeDurationMs = seconds * 1000.0f;
            sound.stopAtFadeEnd = stopAtEnd;
        }
    }

    //the sound may still be a pending request (not yet started); set up the fade there too
    for (auto request = playRequests.begin(); request != playRequests.end(); ++request) {
        if((*request)->soundID == soundID) {
            if(seconds <= 0.0f) {
                (*request)->gain = targetGain;
                (*request)->fadeDurationMs = 0.0f;
            } else {
                (*request)->fadeFrom = (*request)->gain;
                (*request)->fadeTarget = targetGain;
                (*request)->fadeElapsedMs = 0.0f;
                (*request)->fadeDurationMs = seconds * 1000.0f;
                (*request)->stopAtFadeEnd = stopAtEnd;
            }
            break;
        }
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
    if(playingSounds.find(soundID) != playingSounds.end()) {
        playingSounds[soundID]->looped = looped;
    } else {
        for (auto request = playRequests.begin(); request != playRequests.end(); ++request) {
            if((*request)->soundID == soundID) {
                (*request)->looped = looped;
                break;
            }
        }
    }
}

ALHelper::PlayingSound* ALHelper::findSound(uint32_t soundID) {
    std::unordered_map<uint32_t, std::unique_ptr<PlayingSound>>::iterator playing = playingSounds.find(soundID);
    if(playing != playingSounds.end()) {
        return playing->second.get();
    }
    for (std::unique_ptr<PlayingSound>& request : playRequests) {
        if(request->soundID == soundID) {
            return request.get();
        }
    }
    return nullptr;
}

void ALHelper::applyDistances(uint32_t soundID, float referenceDistance, float maxDistance) {
    PlayingSound* sound = findSound(soundID);
    if(sound != nullptr) {
        sound->referenceDistance = referenceDistance;
        sound->maxDistance = maxDistance;
        if(sound->source != 0) {//a request has no source yet, startPlay applies the values
            alSourcef(sound->source, AL_REFERENCE_DISTANCE, referenceDistance);
            alSourcef(sound->source, AL_MAX_DISTANCE, maxDistance);
        }
    }
}

void ALHelper::applyChannel(uint32_t soundID, LimonTypes::AudioChannel channel) {
    PlayingSound* sound = findSound(soundID);
    if(sound != nullptr) {
        sound->channel = channel;
        if(sound->source != 0) {
            applyEffectiveGain(*sound);
        }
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

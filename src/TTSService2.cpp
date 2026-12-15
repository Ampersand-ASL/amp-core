/**
 * Copyright (C) 2025, Bruce MacKinnon KC1FSZ
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
#include <iostream>
#include <cstring> 
#include <fstream>
#include <thread>
#include <chrono>
#include <cmath>

#include "kc1fsz-tools/Log.h"
#include "kc1fsz-tools/Clock.h"
#include "kc1fsz-tools/threadsafequeue2.h"

#include "Message.h"
#include "ThreadUtil.h"
#include "Transcoder_SLIN_48K.h"
#include "amp/Resampler.h"

// DECTalk
#include "epsonapi.h"

using namespace std;

namespace kc1fsz {

    namespace amp {

static void queueTTSEnd(const Message& req, threadsafequeue2<MessageCarrier>* ttsQueueRes) {
    // Send a TTS_END signal so the call will know that this TTS process is finished.
    MessageEmpty res(Message::Type::TTS_END, 0, 0, 0);
    // Swap source/dest
    res.setSource(req.getDestBusId(), req.getDestCallId());
    res.setDest(req.getSourceBusId(), req.getSourceCallId());
    ttsQueueRes->push(res);
}

static threadsafequeue2<MessageCarrier>* ResQueue = 0;
static MessageCarrier TTSReq;
// Used for converting TTS audio to 48k
static amp::Resampler Resampler;
// Used for accumulating 8K blocks
static int16_t audioAcc[BLOCK_SIZE_8K];
static unsigned audioAccSize = 0;

// This function is fired by DECTalk whenever audio data is available. This
// forms complete blocks and then queues audio messages onto the TTS response
// queue.
static short* captureAudio(short *iwave, long length, int phoneme) {
    // Accumulate audio into blocks
    for (unsigned i = 0; i < length; i++) {
        if (iwave)
            audioAcc[audioAccSize++] = iwave[i];
        else 
            audioAcc[audioAccSize++] = 0;
        // Look for a complete block
        if (audioAccSize == BLOCK_SIZE_8K) {

            // Resample 8K->48K
            int16_t pcm48k[BLOCK_SIZE_48K];
            Resampler.resample(audioAcc, BLOCK_SIZE_8K, pcm48k, BLOCK_SIZE_48K);
            // Queue a message
            MessageCarrier res(Message::Type::TTS_AUDIO, CODECType::IAX2_CODEC_PCM_48K, 
                BLOCK_SIZE_48K * sizeof(int16_t), (const uint8_t*)pcm48k, 
                0, 0);
            res.setSource(TTSReq.getDestBusId(), TTSReq.getDestCallId());
            res.setDest(TTSReq.getSourceBusId(), TTSReq.getSourceCallId());
            if (ResQueue)
                ResQueue->push(res);

            audioAccSize = 0;
        }
    }
    // Append
    //ofstream out("output.raw", std::ios_base::app);
    //out.write((const char*)iwave, sizeof(short) * length);
    //out.close();
    return iwave;
}

// ------ Text To Speech Thread ----------------------------------------------

void ttsLoop(Log* loga, threadsafequeue2<MessageCarrier>* ttsQueueReq,
    threadsafequeue2<MessageCarrier>* ttsQueueRes, std::atomic<bool>* runFlag) {

    Log& log = *loga;
    ResQueue = ttsQueueRes;

    setThreadName("TTS");
    lowerThreadPriority();

    log.info("Start TTS thread");

    // Used for converting TTS audio to 48k
    Resampler.setRates(8000, 48000);

    // Initialize DECTalk
    TextToSpeechInit(captureAudio, NULL);

    // 8 kHz, Mono, 16-bit.  
    //TextToSpeechStart((char *)"This is a test", NULL, WAVE_FORMAT_08M16);
    //TextToSpeechSync();

    // Processing loop
    while (runFlag->load()) {

        // Attempt to take a TTS request off the request queue. Use a long
        // timeout to avoid high CPU
        MessageCarrier req;
        if (ttsQueueReq->try_pop(req, 500)) {
            if (req.getType() == Message::Type::TTS_REQ) {

                assert(req.size() == sizeof(PayloadTTS));
                const PayloadTTS* payload = (PayloadTTS*)req.body();

                log.info("TTS request: \"%s\"", payload->req);

                // There is state here so reset at the start of new speech
                Resampler.reset();
                TTSReq = req;
                // 8 kHz, Mono, 16-bit.  
                TextToSpeechStart((char *)payload->req, NULL, WAVE_FORMAT_08M16);
                TextToSpeechSync();
                // Clean up the last block if necessary
                if (audioAccSize) 
                    captureAudio(0, BLOCK_SIZE_8K - audioAccSize, 0);
                // Send a TTS_END signal so the call will know that this TTS process is finished.
                queueTTSEnd(req, ttsQueueRes);

                log.info("TTS complete");
            }
        }
    }

    log.info("End TTS thread");
}

    }
}

#include <iostream>
#include <cassert>

#include "kc1fsz-tools/Common.h"
#include "NetworkAudioFrame.h"
#include "DigitalAudioPortRxHandler.h"

using namespace std;
using namespace kc1fsz;

int main(int,const char**) {
    {
        // Make some fake audio
        NetworkAudioFrame frame0;
        for (unsigned i = 0; i < frame0.audioLen; i++)
            frame0.audio[i] = (i % 2 == 0) ? 0 : 0x18;
        frame0.seq = 77;

        // Pack the frame. The space is a power of two so that it can be used
        // as a DMA buffer
        uint8_t msg[512];
        DigitalAudioPortRxHandler::encodeMsg((const uint8_t*)&frame0, sizeof(frame0), 
            msg, NETWORK_MESSAGE_SIZE);

        DigitalAudioPortRxHandler rxHandler(msg, 512);
        // Not enough data yet
        rxHandler.processRxBuf(0,
            [](const uint8_t* payload, unsigned payloadLen) {
                assert(false);
            });
        // Still not enough data yet
        rxHandler.processRxBuf(NETWORK_MESSAGE_SIZE / 2,
            [&frame0](const uint8_t* payload, unsigned payloadLen) {
                assert(false);
            });           
        // Should have it all now
        rxHandler.processRxBuf(NETWORK_MESSAGE_SIZE,
            [&frame0](const uint8_t* payload, unsigned payloadLen) {
                cout << "Pop 2" << endl;
                // Move into structure
                NetworkAudioFrame frame1;
                frame1.loadFromRaw(payload, payloadLen);
                assert(frame0 == frame1);
            });           
    }
}

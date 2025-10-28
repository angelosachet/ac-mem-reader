#ifndef ACMEMORYREADER_H
#define ACMEMORYREADER_H

#include <string>
#include <windows.h>
#include <vector>
#include "SharedFileOut.h"

class ACMemoryReader {
private:
    struct SMElement {
        HANDLE hMapFile;
        unsigned char* mapFileBuffer;
    };

    SMElement m_physics;
    SMElement m_graphics;
    SMElement m_static;

    SPageFilePhysics* physics_data;
    SPageFileGraphic* graphics_data;
    SPageFileStatic* static_data;

    SOCKET client_socket;
    bool connected;

    int last_completed_laps;
    float last_lap_time;

public:
    ACMemoryReader();
    ~ACMemoryReader();

    bool connectWebSocket();
    bool initSharedMemory();
    bool isSharedMemoryValid();
    std::string createTelemetryData();
    void sendTelemetryData();
    void run();
    void cleanup();

private:
    std::string wstring_to_utf8(const wchar_t* wstr);
    std::string formatLapTime(int timeMs);
};

#endif // ACMEMORYREADER_H
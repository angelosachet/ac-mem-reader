#include "ACMemoryReader.h"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstdlib>
#include <ctime>

ACMemoryReader::ACMemoryReader() {
    // Initialize random seed for masking keys
    srand((unsigned int)time(nullptr));
    
    // Initialize Winsock
    WSADATA wsaData;
    int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (result != 0) {
        std::cout << "WSAStartup failed: " << result << std::endl;
    }
    
    // Initialize shared memory elements
    m_physics.hMapFile = NULL;
    m_physics.mapFileBuffer = nullptr;
    m_graphics.hMapFile = NULL;
    m_graphics.mapFileBuffer = nullptr;
    m_static.hMapFile = NULL;
    m_static.mapFileBuffer = nullptr;
    
    // Initialize pointers
    physics_data = nullptr;
    graphics_data = nullptr;
    static_data = nullptr;
    
    // Initialize socket and connection state
    client_socket = INVALID_SOCKET;
    connected = false;
    
    // Initialize tracking variables
    last_completed_laps = 0;
    last_lap_time = 0.0f;
}

ACMemoryReader::~ACMemoryReader() {
    cleanup();
    WSACleanup();
}

std::string ACMemoryReader::wstring_to_utf8(const wchar_t* wstr) {
    if (!wstr) return "";
    
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, NULL, 0, NULL, NULL);
    std::string result(size_needed - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, &result[0], size_needed, NULL, NULL);
    return result;
}

std::string ACMemoryReader::formatLapTime(int timeMs) {
    if (timeMs <= 0) return "--:--.---";
    
    int minutes = timeMs / 60000;
    int seconds = (timeMs % 60000) / 1000;
    int milliseconds = timeMs % 1000;
    
    std::stringstream ss;
    ss << minutes << ":" 
       << std::setfill('0') << std::setw(2) << seconds << "." 
       << std::setfill('0') << std::setw(3) << milliseconds;
    
    return ss.str();
}

bool ACMemoryReader::connectWebSocket() {
    // Create socket
    client_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (client_socket == INVALID_SOCKET) {
        std::cout << "Socket creation failed: " << WSAGetLastError() << std::endl;
        return false;
    }
    
    // Set socket timeout
    DWORD timeout = 5000; // 5 seconds
    setsockopt(client_socket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
    setsockopt(client_socket, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof(timeout));
    
    // Connect to server
    sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(3001);
    inet_pton(AF_INET, "192.168.0.8", &serverAddr.sin_addr);
    
    int result = connect(client_socket, (sockaddr*)&serverAddr, sizeof(serverAddr));
    if (result == SOCKET_ERROR) {
        std::cout << "Connection failed: " << WSAGetLastError() << std::endl;
        closesocket(client_socket);
        client_socket = INVALID_SOCKET;
        return false;
    }
    
    // Send WebSocket handshake
    std::string handshake = 
        "GET / HTTP/1.1\r\n"
        "Host: 192.168.0.8:3001\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "\r\n";
    
    int sent = send(client_socket, handshake.c_str(), (int)handshake.length(), 0);
    if (sent == SOCKET_ERROR) {
        std::cout << "Failed to send handshake: " << WSAGetLastError() << std::endl;
        closesocket(client_socket);
        client_socket = INVALID_SOCKET;
        return false;
    }
    
    // Read handshake response and validate
    char buffer[1024] = {0};
    int received = recv(client_socket, buffer, sizeof(buffer) - 1, 0);
    if (received <= 0) {
        std::cout << "Failed to receive handshake response: " << WSAGetLastError() << std::endl;
        closesocket(client_socket);
        client_socket = INVALID_SOCKET;
        return false;
    }
    
    buffer[received] = '\0';
    std::string response(buffer);
    
    // Check if handshake was successful
    if (response.find("101 Switching Protocols") == std::string::npos) {
        std::cout << "WebSocket handshake failed. Response: " << response.substr(0, 100) << "..." << std::endl;
        closesocket(client_socket);
        client_socket = INVALID_SOCKET;
        return false;
    }
    
    connected = true;
    std::cout << "WebSocket connected to server successfully" << std::endl;
    return true;
}

bool ACMemoryReader::initSharedMemory() {
    // Initialize Physics shared memory
    TCHAR szNamePhysics[] = TEXT("Local\\acpmf_physics");
    m_physics.hMapFile = CreateFileMapping(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SPageFilePhysics), szNamePhysics);
    if (!m_physics.hMapFile) {
        std::cout << "CreateFileMapping failed for physics: " << GetLastError() << std::endl;
        return false;
    }
    
    m_physics.mapFileBuffer = (unsigned char*)MapViewOfFile(m_physics.hMapFile, FILE_MAP_READ, 0, 0, sizeof(SPageFilePhysics));
    if (!m_physics.mapFileBuffer) {
        std::cout << "MapViewOfFile failed for physics: " << GetLastError() << std::endl;
        return false;
    }
    physics_data = (SPageFilePhysics*)m_physics.mapFileBuffer;
    
    // Initialize Graphics shared memory
    TCHAR szNameGraphics[] = TEXT("Local\\acpmf_graphics");
    m_graphics.hMapFile = CreateFileMapping(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SPageFileGraphic), szNameGraphics);
    if (!m_graphics.hMapFile) {
        std::cout << "CreateFileMapping failed for graphics: " << GetLastError() << std::endl;
        return false;
    }
    
    m_graphics.mapFileBuffer = (unsigned char*)MapViewOfFile(m_graphics.hMapFile, FILE_MAP_READ, 0, 0, sizeof(SPageFileGraphic));
    if (!m_graphics.mapFileBuffer) {
        std::cout << "MapViewOfFile failed for graphics: " << GetLastError() << std::endl;
        return false;
    }
    graphics_data = (SPageFileGraphic*)m_graphics.mapFileBuffer;
    
    // Initialize Static shared memory
    TCHAR szNameStatic[] = TEXT("Local\\acpmf_static");
    m_static.hMapFile = CreateFileMapping(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SPageFileStatic), szNameStatic);
    if (!m_static.hMapFile) {
        std::cout << "CreateFileMapping failed for static: " << GetLastError() << std::endl;
        return false;
    }
    
    m_static.mapFileBuffer = (unsigned char*)MapViewOfFile(m_static.hMapFile, FILE_MAP_READ, 0, 0, sizeof(SPageFileStatic));
    if (!m_static.mapFileBuffer) {
        std::cout << "MapViewOfFile failed for static: " << GetLastError() << std::endl;
        return false;
    }
    static_data = (SPageFileStatic*)m_static.mapFileBuffer;
    
    std::cout << "Successfully connected to AC shared memory!" << std::endl;
    return true;
}

bool ACMemoryReader::isSharedMemoryValid() {
    // Check if shared memory objects are still valid
    if (!m_physics.mapFileBuffer || !m_graphics.mapFileBuffer || !m_static.mapFileBuffer) {
        return false;
    }
    
    // Check if AC is still running by trying to access the data
    try {
        // Try to read a basic value - if AC closed, this might fail or return invalid data
        if (physics_data && graphics_data && static_data) {
            // Simple validation - check if we're getting reasonable values
            float speed = physics_data->speedKmh;
            int rpm = physics_data->rpms;
            
            // If speed and RPM are both exactly 0 for too long, AC might have closed
            // But this is normal when not driving, so we'll just check if the memory is accessible
            return true;
        }
    } catch (...) {
        return false;
    }
    
    return false;
}

std::string ACMemoryReader::createTelemetryData() {
    if (!physics_data || !graphics_data || !static_data) {
        return "";
    }
    
    std::stringstream json;
    json << "{";
    
    // Player and session info
    json << "\"pilot-name\":\"" << wstring_to_utf8(static_data->playerName) << "\",";
    json << "\"car\":\"" << wstring_to_utf8(static_data->carModel) << "\",";
    json << "\"track\":\"" << wstring_to_utf8(static_data->track) << "\",";
    
    // Current lap data
    json << "\"currentLap\":" << (graphics_data->completedLaps + 1) << ",";
    json << "\"laps\":" << graphics_data->numberOfLaps << ",";
    
    // Speed and RPM
    json << "\"speedNow\":" << physics_data->speedKmh << ",";
    json << "\"rpm\":" << physics_data->rpms << ",";
    json << "\"maxRpm\":" << static_data->maxRpm << ",";
    
    // Gear and inputs
    json << "\"gear\":" << physics_data->gear << ",";
    json << "\"gas\":" << physics_data->gas << ",";
    json << "\"brake\":" << physics_data->brake << ",";
    
    // Fuel
    json << "\"fuel\":" << physics_data->fuel << ",";
    json << "\"maxFuel\":" << static_data->maxFuel << ",";
    
    // Session info
    json << "\"sessionType\":" << graphics_data->session << ",";
    json << "\"sessionTimeLeft\":" << graphics_data->sessionTimeLeft << ",";
    json << "\"position\":" << graphics_data->position << ",";
    
    // Lap times data
    json << "\"lapData\":{";
    json << "\"isValid\":true,";
    json << "\"lapTime\":" << graphics_data->iCurrentTime << ",";
    json << "\"bestTime\":" << graphics_data->iBestTime << ",";
    json << "\"lastTime\":" << graphics_data->iLastTime << ",";
    json << "\"sectorTimes\":[";
    if (graphics_data->lastSectorTime > 0) {
        json << graphics_data->lastSectorTime;
    }
    json << "]";
    json << "},";
    
    // Car physics data
    json << "\"carData\":{";
    json << "\"tyrePressure\":[";
    for (int i = 0; i < 4; i++) {
        json << physics_data->wheelsPressure[i];
        if (i < 3) json << ",";
    }
    json << "],";
    json << "\"tyreTemperature\":[";
    for (int i = 0; i < 4; i++) {
        json << physics_data->tyreCoreTemperature[i];
        if (i < 3) json << ",";
    }
    json << "],";
    json << "\"brakeTemperature\":[";
    for (int i = 0; i < 4; i++) {
        json << physics_data->brakeTemp[i];
        if (i < 3) json << ",";
    }
    json << "]";
    json << "},";
    
    // Timestamp
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << std::put_time(std::gmtime(&time_t), "%Y-%m-%dT%H:%M:%S") << "Z";
    json << "\"timestamp\":\"" << ss.str() << "\"";
    
    json << "}";
    
    return json.str();
}

void ACMemoryReader::sendTelemetryData() {
    if (!connected) return;
    
    // Validate shared memory before creating data
    if (!isSharedMemoryValid()) {
        std::cout << "Shared memory invalid - AC may have closed" << std::endl;
        connected = false;
        return;
    }
    
    std::string json_data = createTelemetryData();
    if (json_data.empty()) {
        std::cout << "No telemetry data to send" << std::endl;
        return;
    }
    
    // Create WebSocket frame with proper masking
    std::string frame;
    frame += (char)0x81; // FIN + Text frame
    
    // Add payload length with mask bit set
    if (json_data.length() < 126) {
        frame += (char)(0x80 | json_data.length()); // Set mask bit (0x80) + length
    } else if (json_data.length() < 65536) {
        frame += (char)(0x80 | 126); // Set mask bit + 126
        frame += (char)(json_data.length() >> 8);
        frame += (char)(json_data.length() & 0xFF);
    } else {
        frame += (char)(0x80 | 127); // Set mask bit + 127
        // Add 8 bytes for 64-bit length (simplified for smaller payloads)
        frame += (char)0; frame += (char)0; frame += (char)0; frame += (char)0;
        frame += (char)(json_data.length() >> 24);
        frame += (char)(json_data.length() >> 16);
        frame += (char)(json_data.length() >> 8);
        frame += (char)(json_data.length() & 0xFF);
    }
    
    // Generate a simple masking key (4 bytes)
    char mask[4];
    mask[0] = (char)(rand() & 0xFF);
    mask[1] = (char)(rand() & 0xFF);
    mask[2] = (char)(rand() & 0xFF);
    mask[3] = (char)(rand() & 0xFF);
    
    // Add masking key to frame
    frame += std::string(mask, 4);
    
    // Mask the payload data
    std::string masked_data;
    for (size_t i = 0; i < json_data.length(); i++) {
        masked_data += (char)(json_data[i] ^ mask[i % 4]);
    }
    
    frame += masked_data;
    
    int result = send(client_socket, frame.c_str(), (int)frame.length(), 0);
    if (result == SOCKET_ERROR) {
        int error = WSAGetLastError();
        std::cout << "Send failed: " << error << std::endl;
        connected = false;
    } else {
        // Uncomment the line below to see speed data being sent (debugging)
        // std::cout << "Sent speed: " << physics_data->speedKmh << " km/h" << std::endl;
    }
}

void ACMemoryReader::run() {
    std::cout << "=== Assetto Corsa Memory Reader ===" << std::endl;
    
    while (true) {
        // Connect to WebSocket server
        std::cout << "Connecting to WebSocket server..." << std::endl;
        if (!connectWebSocket()) {
            std::cout << "Failed to connect to WebSocket server! Retrying in 5 seconds..." << std::endl;
            std::this_thread::sleep_for(std::chrono::seconds(5));
            continue;
        }
        
        // Initialize shared memory
        std::cout << "Initializing shared memory..." << std::endl;
        if (!initSharedMemory()) {
            std::cout << "Failed to initialize shared memory!" << std::endl;
            std::cout << "Make sure Assetto Corsa is running with shared memory enabled." << std::endl;
            std::cout << "Retrying in 5 seconds..." << std::endl;
            cleanup();
            std::this_thread::sleep_for(std::chrono::seconds(5));
            continue;
        }
        
        std::cout << "Successfully connected! Sending telemetry data..." << std::endl;
        std::cout << "Press Ctrl+C to stop." << std::endl;
        
        // Main loop - send data every 100ms
        int error_count = 0;
        int data_count = 0;
        while (connected && error_count < 10) {
            try {
                sendTelemetryData();
                error_count = 0; // Reset error count on successful send
                
                // Print speed data every 50 iterations (5 seconds) for debugging
                data_count++;
                if (data_count % 50 == 0 && physics_data) {
                    std::cout << "Speed: " << physics_data->speedKmh << " km/h, RPM: " << physics_data->rpms 
                              << ", Gear: " << physics_data->gear << std::endl;
                }
                
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            } catch (const std::exception& e) {
                std::cout << "Exception in main loop: " << e.what() << std::endl;
                error_count++;
                std::this_thread::sleep_for(std::chrono::milliseconds(1000));
            } catch (...) {
                std::cout << "Unknown exception in main loop" << std::endl;
                error_count++;
                std::this_thread::sleep_for(std::chrono::milliseconds(1000));
            }
        }
        
        if (error_count >= 10) {
            std::cout << "Too many errors, reconnecting..." << std::endl;
        } else {
            std::cout << "Connection lost, attempting to reconnect..." << std::endl;
        }
        
        cleanup();
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
}

void ACMemoryReader::cleanup() {
    if (m_physics.mapFileBuffer) {
        UnmapViewOfFile(m_physics.mapFileBuffer);
        m_physics.mapFileBuffer = nullptr;
    }
    if (m_physics.hMapFile) {
        CloseHandle(m_physics.hMapFile);
        m_physics.hMapFile = NULL;
    }
    
    if (m_graphics.mapFileBuffer) {
        UnmapViewOfFile(m_graphics.mapFileBuffer);
        m_graphics.mapFileBuffer = nullptr;
    }
    if (m_graphics.hMapFile) {
        CloseHandle(m_graphics.hMapFile);
        m_graphics.hMapFile = NULL;
    }
    
    if (m_static.mapFileBuffer) {
        UnmapViewOfFile(m_static.mapFileBuffer);
        m_static.mapFileBuffer = nullptr;
    }
    if (m_static.hMapFile) {
        CloseHandle(m_static.hMapFile);
        m_static.hMapFile = NULL;
    }
    
    if (client_socket != INVALID_SOCKET) {
        closesocket(client_socket);
        client_socket = INVALID_SOCKET;
    }
}
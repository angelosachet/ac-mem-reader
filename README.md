# ACMemoryReader Project

## Overview
The ACMemoryReader project is designed to read shared memory from the Assetto Corsa racing simulation and send telemetry data over a WebSocket connection. This allows for real-time monitoring and analysis of racing data.

## Project Structure
```
ac-memory-reader
├── src
│   ├── main.cpp               # Entry point of the application
│   ├── ACMemoryReader.cpp     # Implementation of the ACMemoryReader class
│   ├── ACMemoryReader.h       # Header file for the ACMemoryReader class
│   └── SharedFileOut.h        # Header file for shared file output definitions
├── include
│   └── websocketpp            # WebSocket++ library files
├── CMakeLists.txt            # CMake configuration file
├── vcpkg.json                 # Dependencies for the project
└── README.md                  # Project documentation
```

## Requirements
- C++11 or higher
- CMake
- vcpkg (for dependency management)

## Setup Instructions
1. **Clone the repository**:
   ```
   git clone <repository-url>
   cd ac-memory-reader
   ```

2. **Install dependencies**:
   Use vcpkg to install the required libraries. Make sure vcpkg is set up correctly and integrated with your CMake environment.

3. **Build the project**:
   ```
   mkdir build
   cd build
   cmake ..
   cmake --build .
   ```

4. **Run the application**:
   After building, you can run the application from the build directory.

## Usage
- Ensure that Assetto Corsa is running with shared memory enabled.
- Start the ACMemoryReader application to begin receiving telemetry data.
- The application will connect to a WebSocket server running on `localhost:3001` and send telemetry data every 100 milliseconds.

## License
This project is licensed under the MIT License. See the LICENSE file for more details.
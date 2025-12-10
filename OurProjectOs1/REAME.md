# Messenger Hub - Windows Communication Suite

A dual-mode communication application for Windows built with native Win32 API and C++. Choose between network-based TCP messaging or ultra-fast shared memory communication.

## Features

### 🌐 TCP Network Mode
- Host/Guest architecture for networked communication
- Connect across different machines or localhost
- Real-time bidirectional messaging over TCP/IP
- Connection status monitoring

### ⚡ Memory Share Mode
- Lightning-fast local machine communication
- Uses memory-mapped files for zero-latency messaging
- Semaphore-based synchronization
- Left/Right peer identification system

### 🎨 Modern Interface
- Clean, gradient-based UI design
- Orange/Blue color scheme
- Custom owner-drawn controls
- Real-time status updates

## Build Instructions

### Requirements
- Windows OS (7 or later)
- CMake 3.18+
- MSVC (Visual Studio 2022) or MinGW-w64

### MSVC Build (Recommended)

```powershell
# Configure
cmake -S . -B build -G "Visual Studio 17 2022" -A x64

# Build
cmake --build build --config Release

# Executable location
build/bin/Release/messenger_hub.exe
```

### MinGW Build

```powershell
# Configure
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release

# Build
cmake --build build

# Executable location
build/bin/messenger_hub.exe
```

## Usage

### Launch GUI
Simply run the executable without arguments:
```powershell
messenger_hub.exe
```
The launcher will present two options: **TCP Network** or **Memory Share**.

### TCP Network Mode

**As Host:**
1. Select "Host" radio button
2. Set port (default: 54000)
3. Click "Connect"
4. Wait for guest to join

**As Guest:**
1. Select "Guest" radio button
2. Enter host IP address
3. Set port (must match host)
4. Click "Connect"

**Command Line:**
```powershell
# Host
messenger_hub.exe --mode host --port 54000

# Guest
messenger_hub.exe --mode guest --host 192.168.1.100 --port 54000
```

### Memory Share Mode

**Setup:**
1. Launch two instances of the application
2. Select "Memory Share" in both
3. Use same room name (e.g., "default")
4. One chooses "Left", other chooses "Right"
5. Click "Launch" in both instances

**Command Line:**
```powershell
# Instance 1
messenger_hub.exe --channel myroom --peer left

# Instance 2
messenger_hub.exe --channel myroom --peer right
```

## Testing Communication

### TCP Mode
1. Start host instance first
2. Start guest instance and connect
3. When status shows "Connected", send messages
4. Messages prefixed with `>> Host:` or `>> Guest:`
5. Received messages show `<< Host:` or `<< Guest:`

### Memory Mode
1. Launch both instances with same room name
2. When status shows "Connected", messaging is enabled
3. Messages tagged as `[OUT][Left]` or `[OUT][Right]`
4. Received messages tagged as `[IN][Left]` or `[IN][Right]`

## Troubleshooting

### Connection Issues (TCP)
- **"Connection refused"**: Ensure host is running first
- **"Bind failed"**: Port is already in use, try different port
- **Firewall blocking**: Allow application through Windows Firewall
- **Wrong IP**: Verify host IP address with `ipconfig`

### Memory Mode Issues
- **Messages not appearing**: Ensure both instances use exact same room name
- **Can't switch sides**: Click "Shutdown" first, then change side
- **Only works locally**: Memory mode requires same physical machine

### General
- **Send button disabled**: Not connected yet - establish connection first
- **UI not responding**: Close and restart application
- **Build errors**: Ensure all dependencies installed (CMake, compiler)

## Technical Details

### Architecture
- **Main Launcher**: `main.cpp` - Entry point with mode selection UI
- **TCP Module**: `tcp_messenger.cpp` - Winsock-based network communication
- **Memory Module**: `mem_messenger.cpp` - Shared memory with semaphores
- **Build System**: CMake with MinGW/MSVC support

### TCP Implementation
- Uses Winsock2 API
- Multi-threaded: worker thread (accept/connect) + receive thread
- UTF-8 encoding for message text
- Graceful connection handling and cleanup

### Memory Implementation
- Memory-mapped file via `CreateFileMapping`/`MapViewOfFile`
- Named semaphores for cross-process signaling
- Ring buffer architecture (48 messages per direction)
- 280 character limit per message
- Lock-free atomic operations for queue indices

### UI Framework
- Pure Win32 API (no external frameworks)
- Owner-drawn buttons with gradients
- Custom window procedures
- Message-based UI updates (WM_USER messages)

## Project Structure

```
MessengerHub/
├── src/
│   ├── main.cpp              # Launcher window
│   ├── tcp_messenger.cpp     # TCP network mode
│   └── mem_messenger.cpp     # Shared memory mode
├── CMakeLists.txt            # Build configuration
├── README.md                 # This file
└── .gitignore               # Git ignore rules
```

## Color Scheme

- Background: Dark Blue (#121829)
- Surface: Medium Blue (#232A3C)
- Primary Accent: Orange (#FF6B35)
- Secondary Accent: Blue (#4B7BEC)
- Text: Light (#F5F8FC)
- Border: Gray-Blue (#374673)

## License

Educational project - Free to use and modify.

## Notes

- No external UI libraries required (Qt, wxWidgets, etc.)
- Static linking configured to avoid DLL dependencies
- Designed for Windows 7+ (requires _WIN32_WINNT=0x0601)
- UTF-8 text encoding throughout
- Thread-safe message handling
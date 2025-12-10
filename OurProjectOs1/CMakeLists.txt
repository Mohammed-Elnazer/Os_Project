cmake_minimum_required(VERSION 3.18)
project(MessengerHub LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)
set(CMAKE_CXX_EXTENSIONS OFF)

# Preprocessor definitions
add_definitions(
    -DUNICODE 
    -D_UNICODE 
    -DWIN32_LEAN_AND_MEAN 
    -D_WIN32_WINNT=0x0601
)

# Source files
set(SOURCE_FILES
    src/main.cpp
    src/tcp_messenger.cpp
    src/mem_messenger.cpp
)

# Executable
add_executable(messenger_hub WIN32 ${SOURCE_FILES})

# Include directories
target_include_directories(messenger_hub PRIVATE ${CMAKE_SOURCE_DIR}/src)

# Link libraries
target_link_libraries(messenger_hub
    ws2_32
    comctl32
    gdi32
    user32
)

# Compiler-specific options
if(MINGW)
    # MinGW static linking
    target_link_options(messenger_hub PRIVATE
        -mwindows
        -municode
        -static
        -static-libgcc
        -static-libstdc++
        -Wl,--subsystem,windows
    )
    target_compile_options(messenger_hub PRIVATE -Wall -Wextra)
elseif(MSVC)
    # MSVC options
    target_link_options(messenger_hub PRIVATE 
        /SUBSYSTEM:WINDOWS
        /ENTRY:wWinMainCRTStartup
    )
    target_compile_options(messenger_hub PRIVATE /W4 /permissive-)
    # Set runtime library to MultiThreaded for static linking
    set_property(TARGET messenger_hub PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Output directory
set_target_properties(messenger_hub PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    OUTPUT_NAME "messenger_hub"
)
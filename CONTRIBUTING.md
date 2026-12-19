# Contributing to OpenSimWheel HUB 2

Thank you for your interest in contributing to **OpenSimWheel HUB 2**!

## Development Stack
* **Language:** Pure C++20 (zero external scripting runtimes required)
* **UI & Rendering:** Dear ImGui + OpenGL 3.3 + GLFW
* **Build System:** CMake 3.20+ (GCC/Clang on Linux, MinGW-w64 on Windows)

## How to Build & Test
1. Configure and compile in Release mode:
   ```bash
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j\$(nproc)
   ```
2. Run the unit tests before submitting a Pull Request:
   ```bash
   ctest --test-dir build --output-on-failure
   ```

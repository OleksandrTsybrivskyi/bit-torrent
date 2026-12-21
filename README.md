# Semester project: Bit-Torrent

Authors (team): [Oleksandr Tsybrivskyi](https://github.com/OleksandrTsybrivskyi)

## Prerequisites

Before compiling this project make sure to use Linux Ubuntu 24.04.5 or newer and install:

```bash
sudo apt update && sudo apt install build-essential g++ cmake valgrind cppcheck libssl-dev
```


## Compilation

to compile the project execute

```bash
mkdir build
cd build/
cmake ..
make
```

Note: the CMake build mode is Debug for assert tests

## Usage

to run in build/ directory execute:

```bash
./bit-torrent <path-to-torrent> [output-path]
```


To run with sanitizers change these lines in CMakeLists.txt

```
#! UndefinedBehaviorSanitizer (UBSan).
#  Info: https://clang.llvm.org/docs/UndefinedBehaviorSanitizer.html
set(ENABLE_UBSan OFF)
#! AddressSanitizer -- detects use after free or after scope exit,
#  memory overflows and leaks.
#  Info: https://github.com/google/sanitizers/wiki/AddressSanitizer
set(ENABLE_ASAN OFF)
```

to ON and execute in build/

```bash
rm -rf *
cmake ..
make
./bit-torrent <path-to-torrent> [output-path]
```

To run with valgrind make sure to switch sanitizers OFF first and then in build recompile project

```bash
rm -rf *
cmake ..
make
valgrind --leak-check=full --show-leak-kinds=all --track-fds=yes ./bit-torrent <path-to-torrent> [outputpath]
```

Sanitizers and Valgrind do not find errors


To run static analyzer enter this command in root dir
```bash
cppcheck --enable=all --std=c++23 --suppress=missingIncludeSystem -I include main.cpp
```

Except [useStlAlgorithm] which is style? no errors

PVS-studio was not used because it has cancelled student subscriptions.

## Results

Successfully downloaded and verified sample.txt (92,063 bytes, 3 pieces) from a public HTTP tracker with 100% SHA-1 piece integrity.

Request pipelining (up to 10 in-flight 16 KB block requests) improved single-peer throughput by ~3x, sustaining ~1.4 MB/s on larger public swarms.

Passed ASan, UBSan, and Valgrind checks with zero memory errors or file descriptor leaks; cppcheck reported no errors.

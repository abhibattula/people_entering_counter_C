cmake_minimum_required(VERSION 3.20)
project(doorway_counter C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# System dependencies
find_package(OpenCV REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)

# cJSON via FetchContent — force static so libcjson.dll is not a runtime dep
include(FetchContent)
FetchContent_Declare(cjson
    GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
    GIT_TAG        acc76239bee01d8e9c858ae2cab296704e52d916)  # v1.7.18
set(ENABLE_CJSON_TEST OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(cjson)
# Fix cJSON target includes (v1.7.18 doesn't set PUBLIC includes)
target_include_directories(cjson PUBLIC
    $<BUILD_INTERFACE:${cjson_SOURCE_DIR}>
    $<INSTALL_INTERFACE:include>)

# mongoose (vendored)
add_library(mongoose STATIC third_party/mongoose.c)
target_include_directories(mongoose PUBLIC third_party)
target_compile_definitions(mongoose PUBLIC
    MG_ENABLE_OPENSSL=0
    MG_ENABLE_MBEDTLS=0
    MG_MAX_RECV_SIZE=10485760)
if(WIN32)
    target_link_libraries(mongoose PUBLIC ws2_32)
endif()

# Pure-C core library (testable without camera/model)
add_library(doorway_core STATIC
    src/config.c
    src/counter.c
    src/tracker.c
    src/db.c
    src/profile.c
    src/calibration_math.c
)
target_include_directories(doorway_core PUBLIC src)
target_link_libraries(doorway_core PUBLIC
    SQLite3::SQLite3
    Threads::Threads
    cjson)

# OpenCV wrapper library (C++ files, pure-C API)
add_library(doorway_cv STATIC
    src/camera.cpp
    src/detector.cpp
    src/overlay.cpp
    src/calibration.cpp
    src/quality.cpp
)
target_include_directories(doorway_cv PUBLIC src)
target_link_libraries(doorway_cv PUBLIC doorway_core ${OpenCV_LIBS})

target_compile_options(doorway_core   PRIVATE -Wall -Wextra)
target_compile_options(doorway_cv     PRIVATE -Wall -Wextra)

# HTTP/stream layer
add_library(doorway_stream STATIC src/stream.c)
target_include_directories(doorway_stream PUBLIC src)
target_link_libraries(doorway_stream PUBLIC doorway_core mongoose)
target_compile_options(doorway_stream PRIVATE -Wall -Wextra)

# Main binary
add_executable(doorway-counter src/main.c)
target_link_libraries(doorway-counter PRIVATE
    doorway_stream doorway_cv doorway_core)
# On MinGW/Windows statically embed GCC/C++ runtimes so the .exe runs without
# libgcc_s_seh-1.dll, libstdc++-6.dll, libwinpthread-1.dll in PATH.
if(MINGW)
    target_link_options(doorway-counter PRIVATE
        -static-libgcc -static-libstdc++ -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive)
endif()

# Tests (link only what each test needs — no OpenCV required)
enable_testing()

add_executable(test_counter tests/test_counter.c src/counter.c)
target_include_directories(test_counter PRIVATE src tests)
# counter.c is pure algorithmic C, no threading primitives
add_test(NAME counter COMMAND test_counter)

# tracker.c uses BBox type and bbox_iou from counter.c
add_executable(test_tracker tests/test_tracker.c src/tracker.c src/counter.c)
target_include_directories(test_tracker PRIVATE src tests)
# tracker.c is pure algorithmic C; counter.c included for bbox_iou shared types
add_test(NAME tracker COMMAND test_tracker)

add_executable(test_db tests/test_db.c src/db.c)
target_include_directories(test_db PRIVATE src tests)
target_link_libraries(test_db PRIVATE SQLite3::SQLite3)
add_test(NAME db COMMAND test_db)

add_executable(test_calibration_math
    tests/test_calibration_math.c src/calibration_math.c)
target_include_directories(test_calibration_math PRIVATE src tests)
add_test(NAME calibration_math COMMAND test_calibration_math)

# On MinGW, DLLs (libsqlite3-0.dll, libwinpthread-1.dll, etc.) live in the
# compiler's bin directory. Add it to PATH for every ctest run so the test
# binaries can find their runtime dependencies without needing run.bat.
if(MINGW)
    get_filename_component(_mingw_bin "${CMAKE_C_COMPILER}" DIRECTORY)
    set_tests_properties(counter tracker db calibration_math PROPERTIES
        ENVIRONMENT "PATH=${_mingw_bin};$ENV{PATH}")
endif()

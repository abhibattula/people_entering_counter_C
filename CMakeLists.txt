cmake_minimum_required(VERSION 3.20)
project(doorway_counter C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Wextra")

# System dependencies
find_package(OpenCV REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)

# cJSON via FetchContent
include(FetchContent)
FetchContent_Declare(cjson
    GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
    GIT_TAG        v1.7.18)
set(ENABLE_CJSON_TEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(cjson)

# mongoose (vendored)
add_library(mongoose STATIC third_party/mongoose.c)
target_include_directories(mongoose PUBLIC third_party)
target_compile_definitions(mongoose PUBLIC
    MG_ENABLE_OPENSSL=0
    MG_ENABLE_MBEDTLS=0)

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

# HTTP/stream layer
add_library(doorway_stream STATIC src/stream.c)
target_include_directories(doorway_stream PUBLIC src)
target_link_libraries(doorway_stream PUBLIC doorway_core mongoose)

# Main binary
add_executable(doorway-counter src/main.c)
target_link_libraries(doorway-counter PRIVATE
    doorway_core doorway_cv doorway_stream)

# Tests (link only what each test needs — no OpenCV required)
enable_testing()

add_executable(test_counter tests/test_counter.c src/counter.c)
target_include_directories(test_counter PRIVATE src tests)
target_link_libraries(test_counter PRIVATE Threads::Threads)
add_test(NAME counter COMMAND test_counter)

add_executable(test_tracker tests/test_tracker.c src/tracker.c src/counter.c)
target_include_directories(test_tracker PRIVATE src tests)
target_link_libraries(test_tracker PRIVATE Threads::Threads)
add_test(NAME tracker COMMAND test_tracker)

add_executable(test_db tests/test_db.c src/db.c)
target_include_directories(test_db PRIVATE src tests)
target_link_libraries(test_db PRIVATE SQLite3::SQLite3)
add_test(NAME db COMMAND test_db)

add_executable(test_calibration_math
    tests/test_calibration_math.c src/calibration_math.c)
target_include_directories(test_calibration_math PRIVATE src tests)
add_test(NAME calibration_math COMMAND test_calibration_math)

cmake_minimum_required(VERSION 3.20)

project(
    linux_cpp_ip_audio_terminal
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(ALSA REQUIRED)

add_library(ip_audio_alsa STATIC
    src/alsa_pcm.cpp
)

target_include_directories(
    ip_audio_alsa
    PUBLIC
    "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(
    ip_audio_alsa
    PUBLIC
    ALSA::ALSA
)

target_compile_options(
    ip_audio_alsa
    PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_executable(audio_sender
    src/audio_sender.cpp
)

add_executable(audio_receiver
    src/audio_receiver.cpp
)

add_executable(realtime_audio_sender
    src/realtime_audio_sender.cpp
)

target_link_libraries(
    realtime_audio_sender
    PRIVATE
    ip_audio_alsa
)

add_executable(realtime_audio_receiver
    src/realtime_audio_receiver.cpp
)

target_link_libraries(
    realtime_audio_receiver
    PRIVATE
    ip_audio_alsa
)

add_executable(packet_header_test
    tests/packet_header_test.cpp
)

add_executable(alsa_null_smoke_test
    tests/alsa_null_smoke_test.cpp
)

target_link_libraries(
    alsa_null_smoke_test
    PRIVATE
    ip_audio_alsa
)

set(PROJECT_TARGETS
    audio_sender
    audio_receiver
    realtime_audio_sender
    realtime_audio_receiver
    packet_header_test
    alsa_null_smoke_test
)

foreach(target IN LISTS PROJECT_TARGETS)
    target_include_directories(
        ${target}
        PRIVATE
        "${PROJECT_SOURCE_DIR}/include"
    )

    target_compile_options(
        ${target}
        PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
endforeach()

enable_testing()

add_test(
    NAME packet_header_round_trip
    COMMAND packet_header_test
)

add_test(
    NAME alsa_null_pcm_smoke
    COMMAND alsa_null_smoke_test
)

set_tests_properties(
    alsa_null_pcm_smoke
    PROPERTIES TIMEOUT 5
)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

add_test(
    NAME udp_loopback_round_trip
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/udp_loopback_test.py"
        "$<TARGET_FILE:audio_receiver>"
        "$<TARGET_FILE:audio_sender>"
)

set_tests_properties(
    udp_loopback_round_trip
    PROPERTIES TIMEOUT 20
)

add_test(
    NAME receiver_protocol_robustness
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/receiver_robustness_test.py"
        "$<TARGET_FILE:audio_receiver>"
)

set_tests_properties(
    receiver_protocol_robustness
    PROPERTIES TIMEOUT 8
)

add_test(
    NAME realtime_null_udp_loopback
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/realtime_null_loopback_test.py"
        "$<TARGET_FILE:realtime_audio_receiver>"
        "$<TARGET_FILE:realtime_audio_sender>"
)

set_tests_properties(
    realtime_null_udp_loopback
    PROPERTIES TIMEOUT 8
)

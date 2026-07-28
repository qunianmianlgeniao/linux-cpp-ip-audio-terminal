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

add_executable(audio_sender
    src/audio_sender.cpp
)

add_executable(audio_receiver
    src/audio_receiver.cpp
)

add_executable(packet_header_test
    tests/packet_header_test.cpp
)

set(PROJECT_TARGETS
    audio_sender
    audio_receiver
    packet_header_test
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

cmake_minimum_required(VERSION 3.21)
project(PortfolioServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /utf-8 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

include(CTest)

if(WIN32)
    add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)
    add_executable(iocp_server src/ServerMain.cpp src/IocpServer.cpp src/Session.cpp)
    target_link_libraries(iocp_server PRIVATE ws2_32)
    add_executable(packet_client src/ClientMain.cpp)
    target_link_libraries(packet_client PRIVATE ws2_32)
endif()

if(BUILD_TESTING)
    add_executable(protocol_tests tests/ProtocolTests.cpp)
    target_include_directories(protocol_tests PRIVATE src)
    add_test(NAME protocol COMMAND protocol_tests)
    if(WIN32)
        find_package(Python3 COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_test(NAME loopback
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/loopback.py
                        $<TARGET_FILE:iocp_server> $<TARGET_FILE:packet_client>)
            set_tests_properties(loopback PROPERTIES TIMEOUT 30)
        endif()
    endif()
endif()

cmake_minimum_required(VERSION 3.20)
project(ant-client VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_definitions(UNICODE _UNICODE)

file(MAKE_DIRECTORY ${CMAKE_SOURCE_DIR}/src/client)
file(MAKE_DIRECTORY ${CMAKE_SOURCE_DIR}/src/service)
file(MAKE_DIRECTORY ${CMAKE_SOURCE_DIR}/src/common)

set(CLIENT_SOURCES
    src/main.cpp
    src/resources.rc
)

add_executable(ant-client WIN32 ${CLIENT_SOURCES})
target_link_libraries(ant-client PRIVATE 
    Shell32.lib 
    User32.lib 
    Gdi32.lib 
    Advapi32.lib
)

if(EXISTS ${CMAKE_SOURCE_DIR}/src/service/ant_service.cpp)
    set(SERVICE_SOURCES
        src/service/ant_service.cpp
    )
    add_executable(ant-service ${SERVICE_SOURCES})
    target_link_libraries(ant-service PRIVATE
        Advapi32.lib 
        Wtsapi32.lib 
        Userenv.lib
    )
endif()

if(MSVC)
    target_compile_options(ant-client PRIVATE /W4 /utf-8)
    if(TARGET ant-service)
        target_compile_options(ant-service PRIVATE /W4 /utf-8)
    endif()
endif()
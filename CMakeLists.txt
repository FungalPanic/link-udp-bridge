cmake_minimum_required(VERSION 3.16)
project(link_udp_bridge CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(BRIDGE_VERSION "0.1.0" CACHE STRING "version shown by the bridge")

include(third_party/link/AbletonLinkConfig.cmake)
add_executable(link-udp-bridge src/main.cpp)
target_compile_definitions(link-udp-bridge PRIVATE BRIDGE_VERSION="${BRIDGE_VERSION}")
target_link_libraries(link-udp-bridge Ableton::Link)
if(WIN32)
  target_link_libraries(link-udp-bridge ws2_32)
endif()
if(MSVC)
  # one .exe with no extra DLLs for the DJ to install
  set_property(TARGET link-udp-bridge PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
endif()

# a stand-in DJ (a Link peer at a set tempo) for testing without rekordbox
add_executable(fake_dj tools/fake_dj.cpp)
target_link_libraries(fake_dj Ableton::Link)

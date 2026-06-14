# Self-contained build for the Minecraft-bridge C++ code.
#
# This is intentionally a standalone CMake project: it builds the bridge
# protocol/decoder library and the `mc_bridge_probe` verification tool WITHOUT
# pulling in the rest of the Luanti engine (no Irrlicht/SDL/etc.). That keeps
# the proof-of-concept buildable and runnable on its own and means it cannot
# affect the main Luanti macOS/Windows/Linux client build.
#
# Build:
#   cmake -S src/network/mcbridge -B build-mcbridge
#   cmake --build build-mcbridge
#   ./build-mcbridge/mc_bridge_probe 127.0.0.1 30000 8
#
# The library target (mcbridge_proto) is what would be linked into the full
# client when wiring the bridge into the GUI (see doc/mc_bridge.md).

cmake_minimum_required(VERSION 3.12)
project(luanti_mcbridge CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Path to Luanti's bundled jsoncpp (../../.. == repo root from this dir).
set(JSONCPP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../lib/jsoncpp")

if(NOT EXISTS "${JSONCPP_DIR}/json/json.h")
	message(FATAL_ERROR "Bundled jsoncpp not found at ${JSONCPP_DIR}")
endif()

# Protocol/decoder + TCP client, reusable by both the probe and the full client.
add_library(mcbridge_proto STATIC
	mc_bridge_protocol.cpp
	mc_bridge_tcp.cpp
	"${JSONCPP_DIR}/jsoncpp.cpp"
)
target_include_directories(mcbridge_proto PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${JSONCPP_DIR}"
)

if(WIN32)
	target_link_libraries(mcbridge_proto PUBLIC ws2_32)
endif()

# Standalone verification tool.
add_executable(mc_bridge_probe mc_bridge_probe.cpp)
target_link_libraries(mc_bridge_probe PRIVATE mcbridge_proto)

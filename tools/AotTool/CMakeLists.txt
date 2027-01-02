cmake_minimum_required(VERSION 3.18)

set(CMAKE_MODULE_PATH
	${CMAKE_CURRENT_SOURCE_DIR}/../../deps/Dependencies/cmake-modules
	${CMAKE_MODULE_PATH}
)
include(Header)

project(AotTool)

#Needs to use the same settings as the emulator that will load the library
set(CODEGEN_USE_INTERPRETER ON CACHE BOOL "" FORCE)
set(USE_AOT_LIBRARY ON CACHE BOOL "" FORCE)

if (NOT TARGET PlayCore)
	add_subdirectory(
		${CMAKE_CURRENT_SOURCE_DIR}/../../Source/
		${CMAKE_CURRENT_BINARY_DIR}/Source
	)
endif()

if(NOT TARGET nlohmann_json)
	add_subdirectory(
		${CMAKE_CURRENT_SOURCE_DIR}/../../deps/Dependencies/nlohmann_json
		${CMAKE_CURRENT_BINARY_DIR}/nlohmann_json
	)
endif()

add_executable(AotTool
	BlockContext.cpp
	Compiler.cpp
	Main.cpp
	Scanner.cpp
	Verifier.cpp

	BlockContext.h
	Compiler.h
	Scanner.h
	Verifier.h
)
target_link_libraries(AotTool PlayCore nlohmann_json)

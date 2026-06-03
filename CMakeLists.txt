cmake_minimum_required(VERSION 3.15...3.28)

# disable testsuite if bundled
if(NOT DEFINED PROJECT_NAME)
	set(NOT_SUBPROJECT ON)
endif()

# Disable building in SRC
if(CMAKE_BINARY_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
	message(FATAL_ERROR "Building in-source is not supported! Create a build dir and remove ${CMAKE_SOURCE_DIR}/CMakeCache.txt")
endif()

# Default build release
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose Release or Debug" FORCE)
endif()

project(marv LANGUAGES CXX VERSION 0.1.0)

# Emit compile_commands.json for clangd / editor tooling.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

include(GNUInstallDirs)
include(marv_warnings)

# Options
option(MARV_BUILD_TESTING "Build UnitTesting project" ${NOT_SUBPROJECT})
option(MARV_BUILD_BENCHMARK "Build Benchmark project" ${NOT_SUBPROJECT})
option(MARV_BUILD_EXAMPLES "Build example programs" ${NOT_SUBPROJECT})
option(MARV_BUILD_DOCS "Build API documentation (requires doxygen)" OFF)
option(MARV_INSTALL "Generate install/export rules for marv" ${NOT_SUBPROJECT})
set(MARV_SANITIZE "OFF" CACHE STRING "Sanitizers: OFF, ON (=address,undefined), or an explicit -fsanitize list (Clang/GCC only)")
set(MARV_TRACK_LEVEL "" CACHE STRING "Tracking tier override: 1, 2, or 3 (empty = auto: 2 in Debug, 1 otherwise)")

# Load Catch2
if(MARV_BUILD_TESTING OR MARV_BUILD_BENCHMARK)
	include(addcatch2)
endif()

# Static Library Target
find_package(Threads REQUIRED)
add_library(${PROJECT_NAME} STATIC
	# Headers
	include/marv/align.h
	include/marv/allocator.h
	include/marv/arena.h
	include/marv/block.h
	include/marv/buffer.h
	include/marv/config.h
	include/marv/facade.h
	include/marv/marv.h
	include/marv/pool.h
	include/marv/source_location.h
	include/marv/details/bits.h
	include/marv/details/chunk.h
	include/marv/details/freelist.h
	include/marv/details/log.h
	include/marv/details/raw_allocator.h
	include/marv/details/tracking.h

	# Source
	src/log.cpp
	src/pool.cpp
	src/tracking.cpp
	src/marv.cpp
)

# Generate <marv/version.h> from the project version declared above. Lives in
# the build tree so it's regenerated when the version changes without dirtying
# the source tree.
configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/include/marv/version.h.in
	${CMAKE_CURRENT_BINARY_DIR}/include/marv/version.h
	@ONLY
)

target_include_directories(${PROJECT_NAME} PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
	$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(${PROJECT_NAME} PUBLIC Threads::Threads)
target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_17)

# The lock-free FreeList uses a 16-byte std::atomic (the tagged head). On some
# platforms — notably GCC/Clang on Linux without inline cmpxchg16b — that lowers
# to libatomic calls (__atomic_*_16) rather than inline instructions, so the
# library and anything using FreeList must link libatomic. It's inlined on
# macOS/AArch64 and MSVC, where this library simply isn't found (and isn't
# needed). PUBLIC so tests and downstream consumers inherit the dependency.
find_library(MARV_LIBATOMIC NAMES atomic libatomic.so.1)
if(MARV_LIBATOMIC)
	target_link_libraries(${PROJECT_NAME} PUBLIC ${MARV_LIBATOMIC})
endif()

# Namespaced alias so consumers can always write marv::marv regardless of
# whether they got the target via add_subdirectory or find_package.
add_library(marv::marv ALIAS ${PROJECT_NAME})

marv_set_warnings(${PROJECT_NAME})

# Sanitizers (Clang/GCC). Applied PUBLIC so the whole in-tree graph
# (tests/benchmarks) is instrumented to match.
if(NOT MARV_SANITIZE STREQUAL "OFF" AND NOT MSVC)
	if(MARV_SANITIZE STREQUAL "ON")
		set(MARV_SANITIZE_LIST "address,undefined")
	else()
		set(MARV_SANITIZE_LIST "${MARV_SANITIZE}")
	endif()
	message(STATUS "marv sanitizers: ${MARV_SANITIZE_LIST}")
	target_compile_options(${PROJECT_NAME} PUBLIC -fsanitize=${MARV_SANITIZE_LIST} -fno-omit-frame-pointer)
	target_link_options(${PROJECT_NAME} PUBLIC -fsanitize=${MARV_SANITIZE_LIST})
endif()

# Tracking tier override. Empty = let config.h decide (2 in Debug, 1 otherwise).
# PUBLIC so tests/benchmarks compile against the same tier as the library —
# the tier must agree across the whole build to keep behaviour consistent.
if(NOT MARV_TRACK_LEVEL STREQUAL "")
	target_compile_definitions(${PROJECT_NAME} PUBLIC MARV_TRACK_LEVEL=${MARV_TRACK_LEVEL})
endif()

# Opt-in global new/delete override. A separate OBJECT library so that linking
# it pulls every override symbol straight into the consumer (a static archive
# might not be searched for operator new). NOT part of the marv library — link
# marv::global_new to install it process-wide. SINGLE-DSO / single-binary only;
# point marv::defaultPool() at the desired pool via setDefaultPool() at startup.
add_library(marv_global_new OBJECT src/global_new.cpp)
target_link_libraries(marv_global_new PUBLIC ${PROJECT_NAME})
target_compile_features(marv_global_new PUBLIC cxx_std_17)
marv_set_warnings(marv_global_new)
# Exported as marv::global_new (not marv::marv_global_new) — the build-tree
# target stays prefixed to avoid colliding with a parent project's targets,
# while find_package consumers and the ALIAS below both see marv::global_new.
set_target_properties(marv_global_new PROPERTIES EXPORT_NAME global_new)
add_library(marv::global_new ALIAS marv_global_new)

# Testing Target
if(MARV_BUILD_TESTING)
	enable_testing()
	add_executable(test-${PROJECT_NAME}
		test/marv.cpp
		test/foundations.cpp
		test/chunk.cpp
		test/arena.cpp
		test/pool.cpp
		test/allocator.cpp
		test/tracking.cpp
	)
	target_link_libraries(test-${PROJECT_NAME} ${PROJECT_NAME} Catch2::Catch2WithMain)
	marv_set_warnings(test-${PROJECT_NAME})
	catch_discover_tests(test-${PROJECT_NAME} TEST_PREFIX "(${PROJECT_NAME}) ")

	# The global new/delete override governs the whole process, so it gets its
	# own standalone executable (linking the marv::global_new object library)
	# rather than being mixed into the Catch2 suite.
	add_executable(test-${PROJECT_NAME}-globalnew test/global_new_main.cpp)
	target_link_libraries(test-${PROJECT_NAME}-globalnew PRIVATE marv::global_new)
	marv_set_warnings(test-${PROJECT_NAME}-globalnew)
	add_test(NAME globalnew COMMAND test-${PROJECT_NAME}-globalnew)

	# Install smoke-test: install to a temp prefix, then configure/build/run a
	# minimal consumer that find_package(marv)s and links marv::global_new —
	# proving the export (including the OBJECT-library override) works end-to-end.
	if(MARV_INSTALL AND NOT CMAKE_CROSSCOMPILING)
		set(_marv_install_prefix "${CMAKE_BINARY_DIR}/test_install_prefix")
		set(_marv_consumer_build "${CMAKE_BINARY_DIR}/test_consumer_build")
		# $<CONFIG> resolves to the config ctest runs (the -C value on multi-
		# config generators, the build type otherwise), so this works for both
		# single-config (Make/Ninja) and multi-config (Visual Studio/Xcode).
		get_property(_marv_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)

		add_test(NAME install.install
			COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}"
			        --prefix "${_marv_install_prefix}" --config $<CONFIG>)
		set_tests_properties(install.install PROPERTIES FIXTURES_SETUP marv_installed)

		# Multi-config generators drop the consumer exe into a per-config subdir;
		# single-config ones put it directly in the build dir.
		if(_marv_multi_config)
			set(_marv_consumer_exe "${_marv_consumer_build}/$<CONFIG>/consumer${CMAKE_EXECUTABLE_SUFFIX}")
		else()
			set(_marv_consumer_exe "${_marv_consumer_build}/consumer${CMAKE_EXECUTABLE_SUFFIX}")
		endif()

		# -DCMAKE_BUILD_TYPE=$<CONFIG> matters for single-config consumers and is
		# harmlessly ignored by multi-config ones.
		add_test(NAME install.consumer_configure
			COMMAND ${CMAKE_COMMAND}
			        -S "${CMAKE_CURRENT_SOURCE_DIR}/test/consumer"
			        -B "${_marv_consumer_build}"
			        "-DCMAKE_PREFIX_PATH=${_marv_install_prefix}"
			        -DCMAKE_BUILD_TYPE=$<CONFIG>)
		set_tests_properties(install.consumer_configure PROPERTIES
			FIXTURES_REQUIRED marv_installed FIXTURES_SETUP marv_consumer_configured)

		add_test(NAME install.consumer_build
			COMMAND ${CMAKE_COMMAND} --build "${_marv_consumer_build}" --config $<CONFIG>)
		set_tests_properties(install.consumer_build PROPERTIES
			FIXTURES_REQUIRED marv_consumer_configured FIXTURES_SETUP marv_consumer_built)

		add_test(NAME install.consumer_run COMMAND "${_marv_consumer_exe}")
		set_tests_properties(install.consumer_run PROPERTIES FIXTURES_REQUIRED marv_consumer_built)
	endif()
endif()

# Benchmark Target
if(MARV_BUILD_BENCHMARK)
	add_executable(bench-${PROJECT_NAME}
		bench/main.cpp
	)
	target_link_libraries(bench-${PROJECT_NAME} ${PROJECT_NAME} Catch2::Catch2WithMain)
	marv_set_warnings(bench-${PROJECT_NAME})
endif()

# Docs — shells out to doxygen on the repo-root Doxyfile.
# Build with: cmake --build build --target docs
if(MARV_BUILD_DOCS)
	find_package(Doxygen REQUIRED)
	add_custom_target(docs
		COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
		COMMENT "Generating API documentation (output in build/docs/html)"
		VERBATIM)
endif()

# Examples — one executable per stem in MARV_EXAMPLES, named example-<stem>.
# Each is self-validating (returns non-zero on a failed check), so they double
# as smoke tests when MARV_BUILD_TESTING is also on.
if(MARV_BUILD_EXAMPLES)
	set(MARV_EXAMPLES pool arena containers)
	foreach(example IN LISTS MARV_EXAMPLES)
		add_executable(example-${example} examples/${example}.cpp)
		target_link_libraries(example-${example} PRIVATE ${PROJECT_NAME})
		target_compile_features(example-${example} PRIVATE cxx_std_17)
		marv_set_warnings(example-${example})
		if(MARV_BUILD_TESTING)
			add_test(NAME example.${example} COMMAND example-${example})
		endif()
	endforeach()
endif()

# Install / Export
if(MARV_INSTALL)
	include(CMakePackageConfigHelpers)

	# Export both the library and the opt-in override. marv_global_new is an
	# OBJECT library: OBJECTS DESTINATION installs its object file(s) and the
	# generated target sets IMPORTED_OBJECTS, so a find_package(marv) consumer
	# that links marv::global_new gets the override objects pulled straight in
	# (same as the add_subdirectory case). The shipped objects are toolchain-
	# coupled — consumers building with a compatible compiler/ABI.
	install(TARGETS ${PROJECT_NAME} marv_global_new
		EXPORT marvTargets
		ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
		LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
		RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
		OBJECTS DESTINATION ${CMAKE_INSTALL_LIBDIR}
	)

	install(DIRECTORY include/
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
		PATTERN "*.in" EXCLUDE
	)

	# Generated version header lives in the build tree — install it explicitly
	# so downstream find_package(marv) consumers can include it.
	install(FILES ${CMAKE_CURRENT_BINARY_DIR}/include/marv/version.h
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/marv
	)

	install(EXPORT marvTargets
		FILE marvTargets.cmake
		NAMESPACE marv::
		DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/marv
	)

	configure_package_config_file(
		${CMAKE_CURRENT_SOURCE_DIR}/cmake/marv-config.cmake.in
		${CMAKE_CURRENT_BINARY_DIR}/marv-config.cmake
		INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/marv
	)

	write_basic_package_version_file(
		${CMAKE_CURRENT_BINARY_DIR}/marv-config-version.cmake
		VERSION ${PROJECT_VERSION}
		COMPATIBILITY SameMajorVersion
	)

	install(FILES
		${CMAKE_CURRENT_BINARY_DIR}/marv-config.cmake
		${CMAKE_CURRENT_BINARY_DIR}/marv-config-version.cmake
		DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/marv
	)
endif()

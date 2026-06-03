cmake_minimum_required(VERSION 3.15)
project(MarvConsumer CXX)

# Stands in for a downstream project consuming an installed marv via
# find_package. Driven by the install.* smoke tests in the top-level build.
find_package(marv REQUIRED CONFIG)

add_executable(consumer main.cpp)
# Link the library and the opt-in global new/delete override. Linking
# marv::global_new (an imported OBJECT library) must pull its override objects
# straight into the executable so operator new/delete are actually replaced.
target_link_libraries(consumer PRIVATE marv::marv marv::global_new)

cmake_minimum_required(VERSION 3.16)
project(pxsys_installed_consumer LANGUAGES C)

find_package(pxsys CONFIG REQUIRED)
add_executable(pxsys_installed_consumer main.c)
target_link_libraries(pxsys_installed_consumer PRIVATE pxsys::core pxsys::pxa)

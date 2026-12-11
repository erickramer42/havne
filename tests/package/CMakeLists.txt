cmake_minimum_required(VERSION 3.21)
project(ecuio_consumer LANGUAGES C)

find_package(ecuio REQUIRED)
add_executable(consumer consumer.c)
target_link_libraries(consumer PRIVATE ecuio::core)

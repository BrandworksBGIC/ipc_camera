CMAKE_MINIMUM_REQUIRED(VERSION 2.8)
project(uacd)

include_directories(./)

add_executable(uacd uacd.c)
target_link_libraries(uacd pthread asound)
install(TARGETS uacd DESTINATION bin)

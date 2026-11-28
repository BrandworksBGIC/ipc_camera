cmake_minimum_required(VERSION 2.8)
project(miniuvc)

INCLUDE_DIRECTORIES(./include)
aux_source_directory(. UVC_SRC)

include_directories("${CMAKE_CURRENT_SOURCE_DIR}/../../linux-custom/usr/include")

add_executable(uvcd ${UVC_SRC}) 
target_link_libraries(uvcd rtstream rtsvideo pthread)
install(TARGETS uvcd RUNTIME DESTINATION bin)

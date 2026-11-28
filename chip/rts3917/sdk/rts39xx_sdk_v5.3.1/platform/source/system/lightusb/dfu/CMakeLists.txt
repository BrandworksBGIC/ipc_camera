CMAKE_MINIMUM_REQUIRED(VERSION 2.8)
project(dfud)

INCLUDE_DIRECTORIES(./)

add_executable(dfud dfud.c)
target_link_libraries(dfud libmtd.a)
install(TARGETS dfud DESTINATION /bin)

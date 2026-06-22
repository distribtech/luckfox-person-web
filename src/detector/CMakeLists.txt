cmake_minimum_required(VERSION 3.4.1)
project(person_detector)

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++11 -Wl,--allow-shlib-undefined")

set(RKNN_RT_LIB ${RKNN_API_PATH}/armhf-uclibc/librknnmrt.so)

include_directories(
    ${RKNN_API_PATH}/include
    ${STB_DIR}
    ${DEMO_INCLUDE_DIR}
)

add_executable(person_detector
    person_detector.cc
    ${DEMO_SRC_DIR}/postprocess.cc
)

target_link_libraries(person_detector ${RKNN_RT_LIB} m stdc++)

install(TARGETS person_detector DESTINATION ./)
install(PROGRAMS ${RKNN_RT_LIB} DESTINATION lib/)

# 最小工程骨架：真正的入口在 main/，应用层代码在 ../src
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(oncall-board)

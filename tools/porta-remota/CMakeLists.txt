cmake_minimum_required(VERSION 3.16)
# Biblioteca de terceiros, baixada ao lado (ver README.md); não vai no repositório.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/tailtiny/components")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(sabia_porta)

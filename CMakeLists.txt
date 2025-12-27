# CMake 프로그램의 최소 버전
cmake_minimum_required(VERSION 3.11)

# 프로젝트 정보
project(
  ModooCode
  VERSION 0.1
  DESCRIPTION "CXL-EC simulator"
  LANGUAGES CXX)

# C++ 표준 명시
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 소스 파일 설정
set(SOURCES
  main.cpp
  cxlEC.cpp
)

# 실행 파일 생성
add_executable (main ${SOURCES})

#///////////////////디버깅///////////////////
# 디버그 옵션 추가
#target_compile_options(main PRIVATE -g -fsanitize=address -static-libasan)
# 메모리 검사(Address Sanitizer) 활성화 (선택 사항)
#target_link_options(main PRIVATE -fsanitize=address)
#///////////////////디버깅///////////////////

# 최적화 옵션 추가
target_compile_options(main PRIVATE -O3)

# 헤더 파일 디렉토리 추가
target_include_directories(main PRIVATE ${CMAKE_SOURCE_DIR})

# PIC(Position Independent Code) 옵션 추가
target_compile_options(main PRIVATE -fPIC)


cmake_minimum_required(VERSION 3.21)

# Static CRT for MSVC (no Visual C++ Redistributable needed). Must be set
# before project().
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Single source of truth for the version: the VERSION file at the repo root.
# CI checks that release tags (vX.Y.Z) match it, and passes it to the installer.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" WINBATHP_VERSION LIMIT_COUNT 1)
project(WinBatHP VERSION ${WINBATHP_VERSION} LANGUAGES CXX RC)

configure_file(res/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h" @ONLY)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_executable(WinBatHP WIN32
  src/main.cpp
  src/battery.cpp
  src/tray_icon.cpp
  src/flyout.cpp
  src/settings.cpp
  res/app.rc
)

# For app.rc: the generated version.h, and app.ico / app.manifest next to it.
target_include_directories(WinBatHP PRIVATE
  "${CMAKE_CURRENT_BINARY_DIR}/generated"
  "${CMAKE_CURRENT_SOURCE_DIR}/res"
)

target_compile_definitions(WinBatHP PRIVATE
  UNICODE _UNICODE
  WIN32_LEAN_AND_MEAN NOMINMAX
  _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A000006
)

# Only system DLLs. No third-party dependencies at all.
target_link_libraries(WinBatHP PRIVATE
  user32 gdi32 shell32 advapi32 setupapi dwmapi
)

if(MSVC)
  target_compile_options(WinBatHP PRIVATE
    /W4 /permissive- /utf-8
    /sdl            # extra security checks (implies /GS buffer-overrun checks)
    /guard:cf       # Control Flow Guard
    /Zc:__cplusplus
  )
  target_link_options(WinBatHP PRIVATE
    /guard:cf
    /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT   # ASLR + DEP
    /MANIFEST:NO                            # manifest comes from app.rc
    "$<$<CONFIG:Release,MinSizeRel,RelWithDebInfo>:/OPT:REF;/OPT:ICF>"
  )
  # Hardware-enforced stack protection (Intel CET / AMD shadow stack): x64 only.
  if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    target_link_options(WinBatHP PRIVATE /CETCOMPAT)
  endif()
  # "Hybrid CRT": static C++ runtime, but the Universal CRT comes from Windows
  # itself, so it gets security fixes through Windows Update and the exe stays small.
  target_link_options(WinBatHP PRIVATE
    "$<$<NOT:$<CONFIG:Debug>>:/NODEFAULTLIB:libucrt.lib;/DEFAULTLIB:ucrt.lib>"
  )
else()
  # MinGW-w64 (useful for CI sanity checks / cross-compiling from Linux).
  target_compile_options(WinBatHP PRIVATE -Wall -Wextra -fstack-protector-strong)
  target_link_options(WinBatHP PRIVATE
    -municode -static
    -Wl,--dynamicbase -Wl,--nxcompat -Wl,--high-entropy-va
  )
endif()

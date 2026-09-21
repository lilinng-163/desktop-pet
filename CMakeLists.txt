cmake_minimum_required(VERSION 3.21)

project(DesktopPet
    VERSION 1.0.0
    DESCRIPTION "Desktop pet with global keyboard / mouse remapping"
    LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Keep build artefacts next to the binary so windeployqt has a single target.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup()

qt_add_executable(DesktopPet
    resources/app.rc
    src/main.cpp
    src/KeyboardLayout.h
    src/KeyboardLayout.cpp
    src/MappingRule.h
    src/MappingRule.cpp
    src/InputSimulator.h
    src/InputSimulator.cpp
    src/MappingEngine.h
    src/MappingEngine.cpp
    src/InputHook.h
    src/InputHook.cpp
    src/PetRenderer.h
    src/PetRenderer.cpp
    src/PetWindow.h
    src/PetWindow.cpp
    src/AutoStart.h
    src/AutoStart.cpp
    src/ForegroundWatcher.h
    src/ForegroundWatcher.cpp
    src/MappingDialog.h
    src/MappingDialog.cpp
)

# GUI subsystem: no console window flashes up when the pet starts.
set_target_properties(DesktopPet PROPERTIES WIN32_EXECUTABLE TRUE)

target_include_directories(DesktopPet PRIVATE src)

target_link_libraries(DesktopPet PRIVATE
    Qt6::Widgets
    # Low-level hooks, SendInput, RegisterHotKey and the window-style helpers
    # all live in user32.
    user32
)

if(MSVC)
    target_compile_options(DesktopPet PRIVATE /W4 /utf-8)
else()
    target_compile_options(DesktopPet PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# ---------------------------------------------------------------------------
# Optional: copy the Qt runtime next to the executable so it can be launched
# straight from the build tree (and from the Explorer, without a PATH entry).
# ---------------------------------------------------------------------------
option(PET_DEPLOY_QT "Run windeployqt after building" OFF)
if(PET_DEPLOY_QT)
    find_program(PET_WINDEPLOYQT windeployqt
        HINTS "${QT6_INSTALL_PREFIX}/bin" "${Qt6_DIR}/../../bin")
    if(PET_WINDEPLOYQT)
        add_custom_command(TARGET DesktopPet POST_BUILD
            COMMAND "${PET_WINDEPLOYQT}" --no-translations --no-system-d3d-compiler
                    --no-opengl-sw "$<TARGET_FILE:DesktopPet>"
            COMMENT "Deploying Qt runtime next to DesktopPet.exe")
    endif()
endif()

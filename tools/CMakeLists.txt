# Dev-only tools -- not part of the shipped app or the ctest suite.
# chart_preview/chart_benchmark/text_board_preview are throwaway GUI harnesses
# for eyeballing a widget's design with synthetic data instead of a real
# serial device.

add_executable(chart_preview chart_preview/main.cpp)
add_executable(chart_benchmark chart_benchmark/main.cpp)
add_executable(text_board_preview text_board_preview/main.cpp)
add_executable(example_preview example_preview/main.cpp)

target_link_libraries(text_board_preview PRIVATE
    Qt6::Widgets
    traceview_dashboard
    traceview_theme
)

target_link_libraries(chart_preview PRIVATE
    Qt6::Widgets
    traceview_ui
    traceview_dashboard
    traceview_theme
)
# The cell header's pause/clear icons are SVG resources; without them the
# --snapshot sheets would show only the hand-drawn gear.
target_sources(chart_preview PRIVATE ${CMAKE_SOURCE_DIR}/resources/icons/ui.qrc)
set_target_properties(chart_preview PROPERTIES AUTORCC ON)

target_link_libraries(chart_benchmark PRIVATE
    Qt6::Widgets
    traceview_dashboard
    traceview_theme
)

target_link_libraries(example_preview PRIVATE
    Qt6::Widgets
    traceview_dashboard
    traceview_theme
)

# Photographs the real MainWindow for the ui-design skill's before/after
# check, so it carries the app's own resources.
add_executable(ui_preview ui_preview/main.cpp
    ${CMAKE_SOURCE_DIR}/resources/icons/app.qrc
    ${CMAKE_SOURCE_DIR}/resources/icons/ui.qrc
    ${CMAKE_SOURCE_DIR}/resources/icons/lucide/lucide.qrc
    ${CMAKE_SOURCE_DIR}/resources/branding/branding.qrc
    ${CMAKE_SOURCE_DIR}/resources/projects/projects.qrc
)
set_target_properties(ui_preview PROPERTIES AUTORCC ON)
target_link_libraries(ui_preview PRIVATE
    Qt6::Widgets
    traceview_ui
    traceview_theme
)
# English plural forms: without them the pictures say "2 device(s)".
qt_add_translations(ui_preview
    TS_FILES ${CMAKE_SOURCE_DIR}/translations/traceview_en.ts
    RESOURCE_PREFIX "/translations"
)

if(WIN32)
    # Same reasoning as TraceView's own post-build step (see root
    # CMakeLists.txt): without deployed DLLs next to the exe, Windows' DLL
    # search falls through to PATH and can pick up an ABI-incompatible Qt
    # build (e.g. an msvc2022_64 Qt install ahead of mingw_64 on PATH),
    # failing to start with STATUS_ENTRY_POINT_NOT_FOUND. Each harness gets
    # its own runtime directory so parallel post-build deployments never race
    # while copying the same Qt DLL.
    foreach(tool chart_preview chart_benchmark text_board_preview example_preview)
        set_target_properties(${tool} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${tool}"
        )
    endforeach()

    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt6 windeployqt
        HINTS "${Qt6_DIR}/../../../bin"
    )
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET chart_preview POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations "$<TARGET_FILE:chart_preview>"
            COMMENT "Deploying Qt runtime DLLs next to chart_preview.exe"
        )
        add_custom_command(TARGET chart_benchmark POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations "$<TARGET_FILE:chart_benchmark>"
            COMMENT "Deploying Qt runtime DLLs next to chart_benchmark.exe"
        )
        add_custom_command(TARGET text_board_preview POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations "$<TARGET_FILE:text_board_preview>"
            COMMENT "Deploying Qt runtime DLLs next to text_board_preview.exe"
        )
        add_custom_command(TARGET example_preview POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations "$<TARGET_FILE:example_preview>"
            COMMENT "Deploying Qt runtime DLLs next to example_preview.exe"
        )
    endif()
endif()

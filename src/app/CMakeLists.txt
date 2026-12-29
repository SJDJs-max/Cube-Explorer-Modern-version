add_executable(CubeExplorerModern WIN32 main.cpp cube_canvas.cpp app_theme.cpp editor_state.cpp formula_window.cpp original_editor_view.cpp pattern_editor_dialog.cpp symmetry_editor_dialog.cpp web_server.cpp)
target_link_libraries(CubeExplorerModern PRIVATE cube_core Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Concurrent Qt6::Network Qt6::PrintSupport)
target_compile_definitions(CubeExplorerModern PRIVATE QT_NO_KEYWORDS CUBE_GUI_VERSION="${PROJECT_VERSION}")
qt_add_resources(CubeExplorerModern "app_icon"
    PREFIX "/" BASE "${CMAKE_SOURCE_DIR}/assets"
    FILES "${CMAKE_SOURCE_DIR}/assets/rubik.ico")
# The original pictures of the symmetry elements and types.
file(GLOB symmetry_pictures CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/symmetry/*.bmp")
qt_add_resources(CubeExplorerModern "symmetry_pictures"
    PREFIX "/" BASE "${CMAKE_SOURCE_DIR}/assets" FILES ${symmetry_pictures})
if(WIN32)
    enable_language(RC)
    configure_file(app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
    add_library(cube_app_icon OBJECT "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
    set_target_properties(cube_app_icon PROPERTIES LINKER_LANGUAGE CXX)
    target_sources(CubeExplorerModern PRIVATE $<TARGET_OBJECTS:cube_app_icon>)
    if(CMAKE_RC_COMPILER MATCHES "windres")
        # Avoid windres constructing an unquoted cpp path inside this spaced workspace.
        set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/app.rc"
            PROPERTIES COMPILE_FLAGS "--preprocessor=gcc --preprocessor-arg=-E --preprocessor-arg=-xc")
    endif()
endif()
if(MINGW)
    target_link_options(CubeExplorerModern PRIVATE -static-libgcc -static-libstdc++)
endif()
if(BUILD_TESTING)
    add_executable(editor_tests ../../tests/editor_tests.cpp editor_state.cpp)
    target_include_directories(editor_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(editor_tests PRIVATE cube_core)
    add_test(NAME editor_tests COMMAND editor_tests)
    add_executable(cube_canvas_tests ../../tests/cube_canvas_tests.cpp cube_canvas.cpp)
    target_include_directories(cube_canvas_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(cube_canvas_tests PRIVATE cube_core Qt6::Widgets)
    add_test(NAME cube_canvas_tests COMMAND cube_canvas_tests)
    set_tests_properties(cube_canvas_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_executable(original_editor_view_tests ../../tests/original_editor_view_tests.cpp original_editor_view.cpp cube_canvas.cpp app_theme.cpp)
    target_include_directories(original_editor_view_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(original_editor_view_tests PRIVATE cube_core Qt6::Widgets)
    add_test(NAME original_editor_view_tests COMMAND original_editor_view_tests)
    add_executable(formula_window_tests ../../tests/formula_window_tests.cpp formula_window.cpp app_theme.cpp)
    target_include_directories(formula_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(formula_window_tests PRIVATE cube_core Qt6::Widgets)
    add_test(NAME formula_window_tests COMMAND formula_window_tests)
    add_executable(result_row_interaction_tests ../../tests/result_row_interaction_tests.cpp cube_canvas.cpp app_theme.cpp)
    target_include_directories(result_row_interaction_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(result_row_interaction_tests PRIVATE cube_core Qt6::Widgets)
    add_test(NAME result_row_interaction_tests COMMAND result_row_interaction_tests)
    set_tests_properties(original_editor_view_tests formula_window_tests result_row_interaction_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
        # Direct CTest runs need the same Qt runtime as the build script.
        get_filename_component(compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        set_tests_properties(cube_canvas_tests original_editor_view_tests formula_window_tests result_row_interaction_tests
            PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${compiler_bin};PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_QPA_PLATFORM_PLUGIN_PATH=set:$<TARGET_FILE_DIR:Qt6::Core>/../plugins/platforms;QT_FATAL_ERROR_DIALOG=set:0")
    endif()
endif()

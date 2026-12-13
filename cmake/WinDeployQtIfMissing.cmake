# Deploy Qt runtime DLLs next to the target when they are missing (Windows).
function(jianyi_windeployqt target_name)
    if(NOT WIN32)
        return()
    endif()

    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt windeployqt.exe
        HINTS "${Qt6_DIR}/../../../bin" "${CMAKE_PREFIX_PATH}/bin"
    )

    if(NOT WINDEPLOYQT_EXECUTABLE)
        message(WARNING "windeployqt not found; skip auto deploy for ${target_name}")
        return()
    endif()

    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E echo "jianyi: checking Qt runtime for $<TARGET_FILE:${target_name}>"
        COMMAND "${WINDEPLOYQT_EXECUTABLE}"
            --no-translations
            --no-system-d3d-compiler
            --no-opengl-sw
            "$<TARGET_FILE:${target_name}>"
        COMMENT "Deploy Qt runtime DLLs if needed"
        VERBATIM
    )
endfunction()

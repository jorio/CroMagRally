# Web build, included from ../CMakeLists.txt. See ../WEB.md.
# Everything that has to be uploaded ends up in the "site" folder of the build directory.

set(WEB_DIR		"${CMAKE_SOURCE_DIR}/web")
set(SITE_DIR	"${CMAKE_BINARY_DIR}/site")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(FFMPEG ffmpeg NO_CMAKE_FIND_ROOT_PATH)
if(NOT FFMPEG)
	message(WARNING "ffmpeg not found: the web version won't have any music")
	set(FFMPEG "")
endif()

target_link_options(${GAME_TARGET} PRIVATE
	-O3
	"SHELL:--js-library ${WEB_DIR}/library.js"
	-sENVIRONMENT=web
	-sALLOW_MEMORY_GROWTH=1
	-sINITIAL_MEMORY=128MB
	-sMAXIMUM_MEMORY=1GB
	-sSTACK_SIZE=1MB
	-sFORCE_FILESYSTEM=1
	-sEXPORTED_RUNTIME_METHODS=FS,addRunDependency,removeRunDependency
	-sINCOMING_MODULE_JS_API=arguments,canvas,preRun,print,printErr,onAbort,locateFile,setStatus,monitorRunDependencies
)

set_target_properties(${GAME_TARGET} PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${SITE_DIR}"
	SUFFIX ".js"
	LINK_DEPENDS "${WEB_DIR}/library.js")

# The page
set(PAGE_OUTPUTS "")
foreach(file index.html page.js touch.js)
	add_custom_command(OUTPUT "${SITE_DIR}/${file}"
		COMMAND ${CMAKE_COMMAND} -E copy "${WEB_DIR}/${file}" "${SITE_DIR}/${file}"
		DEPENDS "${WEB_DIR}/${file}")
	list(APPEND PAGE_OUTPUTS "${SITE_DIR}/${file}")
endforeach()

# Data packs & music
file(GLOB_RECURSE DATA_FILES CONFIGURE_DEPENDS "${GAME_DATADIR}/*")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/packs.stamp"
	COMMAND Python3::Interpreter "${WEB_DIR}/pack.py" "${GAME_DATADIR}" "${SITE_DIR}" --ffmpeg "${FFMPEG}"
	COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_BINARY_DIR}/packs.stamp"
	DEPENDS "${WEB_DIR}/pack.py" ${DATA_FILES}
	COMMENT "Packing game data and compressing music"
	VERBATIM)

add_custom_target(site ALL DEPENDS ${PAGE_OUTPUTS} "${CMAKE_BINARY_DIR}/packs.stamp")

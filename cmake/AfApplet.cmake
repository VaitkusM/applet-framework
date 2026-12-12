# AfApplet.cmake — how applets are built.
#
#   af_add_applet(<name>
#     SOURCES <file>...          # the applet's C++ sources
#     [TITLE <text>]             # page title (default: <name>)
#     [DATA <dir>]               # files shipped with the applet, readable at run time under /data
#     [FILES <file>...]          # extra static files for the site, copied next to index.html
#     [LIBS <target>...])        # extra libraries to link
#
# creates an executable target <name> linked to the framework.
#   * Desktop: a normal program, build/<preset>/.../<name>.
#   * Browser: a self-contained static site in ${CMAKE_BINARY_DIR}/dist/<name>/
#     (index.html, <name>.js, <name>.wasm, optional <name>.data, af.js, ...)
#     that can be served by any web server or published on GitHub Pages.
#
# All Emscripten settings live here, so applets never spell out a linker flag.

include_guard(GLOBAL)

set(AF_WEB_DIR "${AF_ROOT}/web" CACHE INTERNAL "applet-framework web shell files")

function(af_add_applet name)
  cmake_parse_arguments(ARG "" "TITLE;DATA" "SOURCES;FILES;LIBS" ${ARGN})
  if(NOT ARG_SOURCES)
    message(FATAL_ERROR "af_add_applet(${name}): SOURCES is required")
  endif()
  if(NOT ARG_TITLE)
    set(ARG_TITLE "${name}")
  endif()

  add_executable(${name} ${ARG_SOURCES})
  target_link_libraries(${name} PRIVATE af ${ARG_LIBS})
  af_enable_warnings(${name})

  if(ARG_DATA)
    get_filename_component(data_dir "${ARG_DATA}" ABSOLUTE)
  endif()

  if(NOT EMSCRIPTEN)
    # On the desktop the data directory is read in place.
    if(ARG_DATA)
      target_compile_definitions(${name} PRIVATE AF_DATA_DIR="${data_dir}")
    endif()
    return()
  endif()

  set(dist "${CMAKE_BINARY_DIR}/dist/${name}")
  set_target_properties(${name} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${dist}"
    SUFFIX ".js")
  target_compile_definitions(${name} PRIVATE AF_DATA_DIR="/data")
  target_link_options(${name} PRIVATE
    # The page creates the module itself (see web/af.js): `createApplet({canvas})`.
    -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createApplet
    -sENVIRONMENT=web
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2
    -sALLOW_MEMORY_GROWTH=1
    -sSTACK_SIZE=4MB               # meshing and linear algebra use deep stacks
    -sEXPORTED_FUNCTIONS=_main,_malloc,_free
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString,stringToNewUTF8,FS
    "$<$<CONFIG:Debug>:-sASSERTIONS=2;-sGL_ASSERTIONS=1>")
  if(ARG_DATA)
    # Package the data directory into <name>.data, mounted at /data.
    target_link_options(${name} PRIVATE "--preload-file=${data_dir}@/data")
    file(GLOB_RECURSE data_files CONFIGURE_DEPENDS "${data_dir}/*")
    set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS ${data_files})
  endif()

  # The page around the wasm module is written after every link, stamped
  # with a version computed from the files it loads (see AfShell.cmake).
  add_custom_command(TARGET ${name} POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DAF_APPLET_NAME=${name}" "-DAF_APPLET_TITLE=${ARG_TITLE}"
            "-DSHELL=${AF_WEB_DIR}/shell.html" "-DDIST=${dist}" -P "${AF_ROOT}/cmake/AfShell.cmake"
    COMMENT "Writing ${name}/index.html"
    VERBATIM)
  set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS
    "${AF_WEB_DIR}/shell.html" "${AF_ROOT}/cmake/AfShell.cmake")
  # The files copied beside it are part of what the version stands for: a
  # change in any of them must lead to a new stamp, i.e. to that step being
  # run again, so the link depends on them too.
  foreach(file af.js embed.js bridge.js pyodide-host.js)
    configure_file("${AF_WEB_DIR}/${file}" "${dist}/${file}" COPYONLY)
    set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS "${AF_WEB_DIR}/${file}")
  endforeach()
  # The Python client package, for the in-browser console (web/pyodide-host.js).
  file(GLOB python_files CONFIGURE_DEPENDS "${AF_ROOT}/script/python/appletfw/*.py")
  foreach(file ${python_files})
    get_filename_component(file_name "${file}" NAME)
    configure_file("${file}" "${dist}/py/appletfw/${file_name}" COPYONLY)
    set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS "${file}")
  endforeach()
  # The applet's own extra pages, images, ...
  foreach(file ${ARG_FILES})
    get_filename_component(file_name "${file}" NAME)
    get_filename_component(file_path "${file}" ABSOLUTE)
    configure_file("${file}" "${dist}/${file_name}" COPYONLY)
    set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS "${file_path}")
  endforeach()
endfunction()

# af_embed_asset(<target> <symbol> <file>)
#
# Compile a binary file into <target> as
#   extern "C" const unsigned char af_asset_<symbol>[];
#   extern "C" const unsigned int  af_asset_<symbol>_size;
# so that it is available without any file access at run time.
function(af_embed_asset target symbol file)
  get_filename_component(input "${file}" ABSOLUTE)
  set(output "${CMAKE_CURRENT_BINARY_DIR}/af_asset_${symbol}.cc")  # C++: consumers need no C compiler
  add_custom_command(
    OUTPUT "${output}"
    COMMAND ${CMAKE_COMMAND} -DINPUT=${input} -DOUTPUT=${output} -DSYMBOL=af_asset_${symbol}
            -P "${AF_ROOT}/cmake/AfEmbedAsset.cmake"
    DEPENDS "${input}" "${AF_ROOT}/cmake/AfEmbedAsset.cmake"
    COMMENT "Embedding ${file}"
    VERBATIM)
  target_sources(${target} PRIVATE "${output}")
endfunction()

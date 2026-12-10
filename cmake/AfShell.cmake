# Script mode helper of af_add_applet(): write DIST/index.html from SHELL.
#
# The page loads every other file of the applet with "?v=<version>" appended,
# where the version is a hash of all those files.  A browser (or a CDN such as
# GitHub Pages) may keep old copies of the files for a while; with the version
# in the URL it can never combine the JavaScript of one build with the
# WebAssembly of another, which fails in obscure ways.
file(GLOB_RECURSE files "${DIST}/*")
list(SORT files)
set(digest "")
foreach(file ${files})
  if(NOT file STREQUAL "${DIST}/index.html")
    file(SHA256 "${file}" hash)
    string(APPEND digest "${hash}")
  endif()
endforeach()
string(SHA256 digest "${digest}")
string(SUBSTRING "${digest}" 0 12 AF_APPLET_VERSION)
configure_file("${SHELL}" "${DIST}/index.html" @ONLY)

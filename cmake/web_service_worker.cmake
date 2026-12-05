# Writes the site's sw.js from web/sw.js with the version from the generated
# matnes_version.h (run after every link of the web build), so each build is a
# new service worker with its own cache. Only rewritten when it changes.
#   cmake -DINPUT=web/sw.js -DOUTPUT=site/sw.js -DVERSION_HEADER=.../matnes_version.h -P web_service_worker.cmake
file(READ "${VERSION_HEADER}" header)
if(header MATCHES "version = \"([^\"]+)\"")
    set(version "${CMAKE_MATCH_1}")
else()
    set(version "unknown")
endif()
file(READ "${INPUT}" content)
string(REPLACE "@MATNES_VERSION@" "${version}" content "${content}")
if(EXISTS "${OUTPUT}")
    file(READ "${OUTPUT}" previous)
endif()
if(NOT previous STREQUAL content)
    file(WRITE "${OUTPUT}" "${content}")
endif()

# The third-party code the tree builds against, in one place: what it fetches and builds itself, each project at a
# pinned archive and never a system's, with the tree's own flags and sanitizer (ThreadSanitizer needs that of every
# library whose locks it is to see); then what it finds in the vcpkg set, OpenSceneGraph, Bullet, MyGUI and the rest.
# Every fetched project is a system's to the tree (`SYSTEM`), whose warnings are its own, and builds only what the
# tree links (`EXCLUDE_FROM_ALL`). `extern/` holds what is vendored.

include(FetchContent)

# Each project's own settings stay inside the block; Crashpad's folder leaves it, for
# `components/crashcatcher/CMakeLists.txt`, which builds one of its files into every executable.
block(SCOPE_FOR VARIABLES PROPAGATE CRASHPAD_SOURCE_DIR)
    # A third party's warnings are its own (`docs/build.md`): off, by `-w` on Clang, which wins over
    # any `-W` a project adds after it. Each project sets its own MSVC level, which `/w` would override with a
    # D9025 a file, so MSVC turns off the one warning a project raises, on its target.
    if(NOT MSVC)
        string(APPEND CMAKE_C_FLAGS " -w")
        string(APPEND CMAKE_CXX_FLAGS " -w")
    endif()
    set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)

    # SDL3, the pinned release built static, so a package carries it inside the binaries. Ahead of the
    # tree's own definitions, which are not SDL's: Windows's `NOGDI` and `NOMB` take out what SDL's video
    # is built on.
    FetchContent_Declare(
        SDL3
        URL
            https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz
        URL_HASH
            SHA512=6ac2566e58f4db58112dcf328ee829f855f5f3c00329ebb358be706f8958fa980d0e0d7247678b76a8bc6e9137fc4a17424d84105f39de178af3a99680559d63
        SOURCE_DIR fetched/sdl3
        SYSTEM
        EXCLUDE_FROM_ALL
    )
    set(SDL_SHARED OFF)
    set(SDL_STATIC ON)
    FetchContent_MakeAvailable(SDL3)

    # Recast at the commit pinned here on every system, built in, and never a system's: the navigator's
    # tiles are its output, and `NavMeshTileStore::sTileVersion` keys them by it, which a distribution's
    # own build moves without a version to say so (`DetourNavigatorTileVersionTest`).
    FetchContent_Declare(
        recastnavigation
        URL
            https://github.com/OpenMW/recastnavigation/archive/03259f3287ff8330f0d66fcd98d022edddffaa97.zip
        URL_HASH
            SHA512=63db2ac90904764d7f1466d3c95994ec51d777cddd870b70f8ef674c09ed166b3d16ffc4ac1d18d0eab865fda4bf51b6ea17049025b66a338d3cadd0f48dc712
        SOURCE_DIR fetched/recastnavigation
        SYSTEM
        EXCLUDE_FROM_ALL
    )
    set(BUILD_SHARED_LIBS OFF)
    set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "")
    set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "")
    set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "")
    FetchContent_MakeAvailable(recastnavigation)

    # yaml-cpp, built static.
    FetchContent_Declare(
        yaml-cpp
        URL
            https://github.com/jbeder/yaml-cpp/archive/refs/tags/yaml-cpp-0.9.0.tar.gz
        URL_HASH
            SHA512=59f730e8c5744f1ccd542c1144db8d4d949012f72aab0b84ba4a818db25a0f847569b61238ab72ed5b0b2e9482b8d5007651b7185f4ca9e99045d5160259b565
        SOURCE_DIR fetched/yaml-cpp
        SYSTEM
        EXCLUDE_FROM_ALL
    )
    set(YAML_BUILD_SHARED_LIBS OFF)
    FetchContent_MakeAvailable(yaml-cpp)
    target_compile_options(yaml-cpp PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/wd4267>)

    # glm, the vectors and matrices of the Lua bindings and `Misc` beside OSG's: its headers alone, populated
    # without its project, as Crashpad's submodules are. The tree builds none of glm's sources, and glm 1.0.1's
    # project states a policy version CMake deprecates, which the presets make a configure's error.
    FetchContent_Declare(
        glm
        URL
            https://github.com/g-truc/glm/archive/refs/tags/1.0.1.tar.gz
        URL_HASH
            SHA512=c6c6fa1ea7a7e97820e36ee042a78be248ae828c99c1b1111080d9bf334a5160c9993a70312351c92a867cd49907c95f9f357c8dfe2bc29946da6e83e27ba20c
        SOURCE_DIR fetched/glm
        SOURCE_SUBDIR not-a-project
    )
    FetchContent_MakeAvailable(glm)
    # Imported, so its headers are a system's, as every fetched project's are. Default-constructed glm types start
    # as zero or identity, as the OSG types they stand beside do: on the one target that carries glm's headers, so
    # every file that can include them compiles one glm (ODR).
    add_library(glm::glm INTERFACE IMPORTED)
    target_include_directories(glm::glm INTERFACE "${glm_SOURCE_DIR}")
    target_compile_definitions(glm::glm INTERFACE GLM_FORCE_CTOR_INIT)

    if(BUILD_TESTING)
        FetchContent_Declare(
            googletest
            URL
                https://github.com/google/googletest/archive/refs/tags/v1.18.0.zip
            URL_HASH
                SHA512=68cdce1c185237862e3bcf73a9b8f485fa611307228122d8f8863b7faf6354d8ff0d9d1551f3533bdc1b01655a731e8e72027b72d8e0b20e63a4582c06708f78
            SOURCE_DIR fetched/googletest
            SYSTEM
            EXCLUDE_FROM_ALL
        )
        set(INSTALL_GTEST OFF)
        FetchContent_MakeAvailable(googletest)

        # 1.10, whose header no longer reads `__COUNTER__` in an `#if`, which Clang 23 counts a C2y extension
        # and 1.8's own `-pedantic-errors` made an error.
        FetchContent_Declare(
            benchmark
            URL
                https://github.com/google/benchmark/archive/refs/tags/v1.10.0.zip
            URL_HASH
                SHA512=9aaa9f7bbaa0dfa3a34932f31c0dad5cef5b5c15a7da2ac4e6567c29428b43e791f1d9a7c2541127cbde199d3e7c4a61516ae4c06db2962503082bb851bae8d0
            SOURCE_DIR fetched/benchmark
            SYSTEM
            EXCLUDE_FROM_ALL
        )
        set(BENCHMARK_ENABLE_TESTING OFF)
        set(BENCHMARK_ENABLE_INSTALL OFF)
        set(BENCHMARK_ENABLE_GTEST_TESTS OFF)
        set(BENCHMARK_ENABLE_WERROR OFF)
        FetchContent_MakeAvailable(benchmark)
    endif()

    # volk, which loads the Vulkan loader when the first instance is made rather than when the program
    # starts: no program imports it, so the game starts on a machine with no loader or an old one and says
    # why it cannot draw there, and the ray tracer refuses the loader by name (`Instance`). At the SDK
    # version of the set's Vulkan headers.
    FetchContent_Declare(
        volk
        URL
            https://github.com/zeux/volk/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz
        URL_HASH
            SHA512=c1d97fb4419effe08e84dc83e220229e1a070359b4d7187cfd54142df0dd0cee525d791d89e0deadb399d270772805ba1f48f8f6c6f3dd3820a44a947ca297db
        SOURCE_DIR fetched/volk
        SYSTEM
        EXCLUDE_FROM_ALL
    )
    set(VOLK_HEADERS_ONLY ON)
    set(VOLK_PULL_IN_VULKAN OFF)
    FetchContent_MakeAvailable(volk)

    # Vulkan Memory Allocator, behind `device/memory/memory.hpp`.
    FetchContent_Declare(
        VulkanMemoryAllocator
        URL
            https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/archive/refs/tags/v3.5.0.tar.gz
        URL_HASH
            SHA512=ad6232fa175aea9cfd16f240eed541eb1fb86349aa98c94ae874de85dd53ae78b1db9b293556d8f178c0648e2287f63109caede8595a1ba9ff244c9ddb0b9c48
        SOURCE_DIR fetched/vma
        SYSTEM
        EXCLUDE_FROM_ALL
    )
    FetchContent_MakeAvailable(VulkanMemoryAllocator)

    include("${CMAKE_CURRENT_LIST_DIR}/../extern/crashpad.cmake")
endblock()

# What the tree finds and never fetches: the vcpkg set (`vcpkg.json`), static, through the toolchain file the presets
# name, and the system's OpenGL, X11 and Threads. Each package by its own CMake files where it installs them; a
# package whose files define no target gets an imported interface target here, carrying its headers, its libraries
# and the definitions its headers need, so that only what links it compiles against it; imported, so its headers are
# a system's. No version floors: the set is the one version the tree is built against.

# A library the set installs no CMake files for, or files that define no target: an imported target of its archive,
# found by `NAMES` (in the folder `IN` alone where it is given), with the folder of its `HEADER` (under one of
# `HEADER_SUFFIXES`) and `LINKS`, what its archive calls.
function(openmw_import_archive target)
    cmake_parse_arguments(PARSE_ARGV 1 archive "" "HEADER;IN" "NAMES;HEADER_SUFFIXES;LINKS")
    string(MAKE_C_IDENTIFIER "${target}" id)
    if(archive_IN)
        set(only NO_DEFAULT_PATH)
    endif()
    find_library(
        ${id}_LIBRARY
        NAMES
            ${archive_NAMES}
        PATHS
            ${archive_IN}
            ${only}
        REQUIRED
    )
    add_library(${target} STATIC IMPORTED)
    set_target_properties(
        ${target}
        PROPERTIES
            IMPORTED_LOCATION
                "${${id}_LIBRARY}"
    )
    if(archive_HEADER)
        find_path(${id}_INCLUDE_DIR ${archive_HEADER} PATH_SUFFIXES ${archive_HEADER_SUFFIXES} REQUIRED)
        set_target_properties(
            ${target}
            PROPERTIES
                INTERFACE_INCLUDE_DIRECTORIES
                    "${${id}_INCLUDE_DIR}"
        )
    endif()
    target_link_libraries(${target} INTERFACE ${archive_LINKS})
endfunction()

set(OpenGL_GL_PREFERENCE LEGACY) # GL2; GLVND's is for GL3 and up.
find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)
find_package(Freetype REQUIRED)
find_package(ZLIB REQUIRED)
find_package(lz4 CONFIG REQUIRED)
find_package(OpenAL CONFIG REQUIRED)
find_package(
    ICU
    REQUIRED
    COMPONENTS
        uc
        i18n
        data
)
find_package(
    Boost
    CONFIG
    REQUIRED
    COMPONENTS
        filesystem
        iostreams
        program_options
)
# MyGUI 3.4.3 installs no CMake files, and pkg-config's on Linux alone, which names neither the FreeType its
# archive calls nor the definitions its headers need: its header and its archive, found in the set.
openmw_import_archive(
    MyGUI::MyGUI
    NAMES
        MyGUIEngineStatic
    HEADER MyGUI.h
    HEADER_SUFFIXES
        MYGUI
    LINKS
        Freetype::Freetype
)
target_compile_definitions(
    MyGUI::MyGUI
    INTERFACE
        MYGUI_DONT_USE_OBSOLETE
        MYGUI_STATIC
)
find_package(VulkanHeaders CONFIG REQUIRED)

find_package(
    Qt6
    REQUIRED
    COMPONENTS
        Core
        Widgets
        Network
        OpenGL
        OpenGLWidgets
        LinguistTools
        Svg
        UiTools
)
# The windowing platforms a Qt program opens on, which the static Qt links into it: Qt's default, X11's on Linux and
# Windows' own, and on Linux Wayland's beside it, so a session with no XWayland opens it too.
function(openmw_qt_platforms target)
    if(LINUX)
        qt_import_plugins(${target} INCLUDE Qt6::QWaylandIntegrationPlugin)
    endif()
endfunction()

# libunshield for the wizard, which unpacks the installer's archives everywhere but on Windows, whose players run
# the installer itself. Its port installs no CMake files, and its pkg-config file names none of the zlib its
# archive calls.
if(NOT WIN32)
    openmw_import_archive(Unshield::Unshield NAMES unshield HEADER libunshield.h LINKS ZLIB::ZLIB)
endif()

# FFmpeg through the set's own find module, which names every library its static ones link.
find_package(FFMPEG REQUIRED)
add_library(FFmpeg::FFmpeg INTERFACE IMPORTED)
target_include_directories(FFmpeg::FFmpeg INTERFACE ${FFMPEG_INCLUDE_DIRS})
target_link_directories(FFmpeg::FFmpeg INTERFACE ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(FFmpeg::FFmpeg INTERFACE ${FFMPEG_LIBRARIES})
# Required for building the FFmpeg headers
target_compile_definitions(FFmpeg::FFmpeg INTERFACE __STDC_CONSTANT_MACROS)

# Bullet in double precision and with its locks, built here from the version the set holds: the set's is built without
# them, under which `async num threads` past one is one. The archive is the one the set's port names, by the port's own
# hash. Two of its libraries, by its files and not its project, which states a policy version CMake deprecates and
# options of its own for the compiler. `BT_THREADSAFE` is stated to every reader as well, because its headers inline a
# pool's lock.
FetchContent_Declare(
    bullet
    URL
        https://github.com/bulletphysics/bullet3/archive/3.25.tar.gz
    URL_HASH
        SHA512=7086e5fcf69635801bb311261173cb8d173b712ca1bd78be03df48fad884674e85512861190e45a1a62d5627aaad65cde08c175c44a3be9afa410d3dfd5358d4
    SOURCE_DIR fetched/bullet
    SOURCE_SUBDIR not-a-project
)
FetchContent_MakeAvailable(bullet)
file(
    GLOB_RECURSE bullet_sources
    "${bullet_SOURCE_DIR}/src/BulletCollision/*.cpp"
    "${bullet_SOURCE_DIR}/src/LinearMath/*.cpp"
)
if(NOT bullet_sources)
    message(FATAL_ERROR "Bullet in ${bullet_SOURCE_DIR} has no sources")
endif()
add_library(openmw-bullet STATIC EXCLUDE_FROM_ALL ${bullet_sources})
set_target_properties(
    openmw-bullet
    PROPERTIES
        COMPILE_WARNING_AS_ERROR
            OFF
        CXX_CLANG_TIDY
            ""
        CXX_STANDARD
            17
        UNITY_BUILD
            OFF
)
target_include_directories(openmw-bullet PRIVATE "${bullet_SOURCE_DIR}/src")
target_compile_definitions(
    openmw-bullet
    PRIVATE
        BT_USE_DOUBLE_PRECISION
        BT_THREADSAFE=1
)
target_compile_options(openmw-bullet PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>)
add_library(Bullet::Bullet INTERFACE IMPORTED)
target_include_directories(Bullet::Bullet INTERFACE "${bullet_SOURCE_DIR}/src")
target_link_libraries(Bullet::Bullet INTERFACE openmw-bullet)
target_compile_definitions(
    Bullet::Bullet
    INTERFACE
        BT_USE_DOUBLE_PRECISION
        BT_THREADSAFE=1
)

# OpenSceneGraph, OpenMW's fork, static: one target a library of its, each with the headers and with what
# its archive calls, which no file of the port states, and the headers alone for what names its types and
# calls nothing of it, the build's table makers. `OSG_HAS_MULTIVIEW` stays undefined: the fork at the commit
# the set pins has no multiview (`osg::Camera::FACE_CONTROLLED_BY_MULTIVIEW_SHADER`). The plugins the tree reads
# with are linked into every program that links the components and registered there
# (`components/resource/osgplugins.cpp.in`).
find_package(
    OpenSceneGraph
    REQUIRED
        osgAnimation
        osgDB
        osgGA
        osgFX
        osgParticle
        osgText
        osgUtil
        osgShadow
        osgSim
        osgViewer
)
add_library(OpenSceneGraph::headers INTERFACE IMPORTED)
target_include_directories(OpenSceneGraph::headers INTERFACE ${OPENSCENEGRAPH_INCLUDE_DIRS})
foreach(
    library
    OpenThreads
    osg
    osgAnimation
    osgDB
    osgGA
    osgFX
    osgParticle
    osgText
    osgUtil
    osgShadow
    osgSim
    osgViewer
)
    string(TOUPPER ${library} upper)
    add_library(OpenSceneGraph::${library} INTERFACE IMPORTED)
    target_link_libraries(
        OpenSceneGraph::${library}
        INTERFACE
            OpenSceneGraph::headers
            ${${upper}_LIBRARIES}
    )
endforeach()
target_link_libraries(OpenSceneGraph::OpenThreads INTERFACE Threads::Threads)
target_link_libraries(
    OpenSceneGraph::osg
    INTERFACE
        OpenSceneGraph::OpenThreads
        OpenGL::GL
        ${CMAKE_DL_LIBS}
)
target_link_libraries(
    OpenSceneGraph::osgDB
    INTERFACE
        OpenSceneGraph::osg
        ZLIB::ZLIB
)
if(WIN32)
    target_link_libraries(
        OpenSceneGraph::osgViewer
        INTERFACE
            OpenSceneGraph::osgText
            OpenSceneGraph::osgGA
    )
else()
    find_package(X11 REQUIRED COMPONENTS Xinerama)
    target_link_libraries(
        OpenSceneGraph::osgViewer
        INTERFACE
            OpenSceneGraph::osgText
            OpenSceneGraph::osgGA
            X11::X11
            X11::Xinerama
    )
endif()

# The plugins, each an archive in OSG's plugin folder with what it calls.
set(USED_OSG_PLUGINS
    osgdb_bmp
    osgdb_dae
    osgdb_dds
    osgdb_freetype
    osgdb_jpeg
    osgdb_osg
    osgdb_png
    osgdb_serializers_osg
    osgdb_tga
)
find_package(PNG REQUIRED)
find_package(JPEG REQUIRED)
find_package(LibXml2 REQUIRED)
find_package(minizip CONFIG REQUIRED)
find_package(uriparser CONFIG REQUIRED)
# By the set's own folder: the port installs its config under `share/collada-dom`, which CMake's search for
# `collada_dom` does not name, so it would take a system's instead.
find_package(
    collada_dom
    CONFIG
    REQUIRED
    PATHS
        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/collada-dom"
    NO_DEFAULT_PATH
)
# Named as its config means to name it and fails to, its version unset there: with MSVC's suffix on Windows,
# which the port's own patch fixes at `vc140-mt`.
set(collada_dom_name "collada-dom${collada_dom_VERSION_MAJOR}.${collada_dom_VERSION_MINOR}-dp")
find_library(
    collada_dom_library
    NAMES
        ${collada_dom_name}
        ${collada_dom_name}-vc140-mt
    PATHS
        ${COLLADA_DOM_LIBRARY_DIRS}
    NO_DEFAULT_PATH
    REQUIRED
)
set(osgdb_png_calls PNG::PNG)
set(osgdb_jpeg_calls JPEG::JPEG)
set(osgdb_freetype_calls Freetype::Freetype)
set(osgdb_dae_calls
    "${collada_dom_library}"
    LibXml2::LibXml2
    MINIZIP::minizipstatic
    uriparser::uriparser
    Boost::filesystem
)
cmake_path(GET OSGDB_LIBRARY PARENT_PATH osgdb_folder)
foreach(plugin IN LISTS USED_OSG_PLUGINS)
    openmw_import_archive(
        OpenSceneGraph::${plugin}
        NAMES
            ${plugin}
        IN "${osgdb_folder}/osgPlugins-${OPENSCENEGRAPH_VERSION}"
        LINKS
            OpenSceneGraph::osgDB
            ${${plugin}_calls}
    )
endforeach()

# LuaJIT, the Lua every build runs scripts on, built here from the version the set holds with `luajit/plainudata.patch`:
# its collector stops the scripts for as long as it takes to walk every userdata made since its last cycle, a tenth of
# a second and more under a large mod list, and the patch takes the ones without a finalizer out of that walk a few at
# a time. By LuaJIT's own makefile on Linux and its own script for MSVC on Windows, as it has no CMake project.
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/luajit/plainudata.patch" luajit_patch_digest)
find_package(Git REQUIRED)
FetchContent_Declare(
    luajit
    URL
        https://github.com/LuaJIT/LuaJIT/archive/2a8e017ef1ece6a95b983ffca073d30609dce7c4.tar.gz
    URL_HASH
        SHA512=03a95a4be7676a4bd1cef4e22ef73162263eb7b34d8e8ae4622acefd4a64c6a79775de53ca191f0971db8c56a75017634574c35f8b78d8e3a3fa8124779bde6c
    SOURCE_DIR fetched/luajit
    SOURCE_SUBDIR not-a-project
    # Git's search for a repository ends below the tree's own, inside which it would apply nothing and say nothing.
    # The patch's digest is there so an edit to it extracts LuaJIT afresh, as Crashpad's is.
    PATCH_COMMAND
        ${CMAKE_COMMAND} -E env OPENMW_PATCH_DIGEST=${luajit_patch_digest} GIT_CEILING_DIRECTORIES=<SOURCE_DIR>/..
        ${GIT_EXECUTABLE} apply --ignore-whitespace "${CMAKE_CURRENT_LIST_DIR}/luajit/plainudata.patch"
)
FetchContent_MakeAvailable(luajit)
set(luajit_folder "${luajit_SOURCE_DIR}/src")
file(STRINGS "${luajit_folder}/luajit_rolling.h" luajit_patched REGEX LUAJIT_HAS_GCINFO)
if(NOT luajit_patched)
    message(FATAL_ERROR "LuaJIT in ${luajit_SOURCE_DIR} does not carry cmake/luajit/plainudata.patch")
endif()
if(MSVC)
    set(luajit_archive "${luajit_folder}/lua51.lib")
    # `CL`'s options come ahead of the script's own; the script ends in success whatever failed, so the archive is
    # deleted first and asked for after.
    set(luajit_build
        ${CMAKE_COMMAND}
        -E
        env
        "CL=${openmw_codegen_msvc}"
        cmd
        /c
        ".\\msvcbuild.bat"
        static
    )
else()
    set(luajit_archive "${luajit_folder}/libluajit.a")
    separate_arguments(
        luajit_flags
        UNIX_COMMAND
        "${openmw_toolchain_linux} ${openmw_codegen_linux} ${openmw_codegen_gnu}"
    )
    list(JOIN luajit_flags " " luajit_flags)
    find_program(
        OPENMW_MAKE
        NAMES
            gmake
            make
        REQUIRED
    )
    set(luajit_build
        ${OPENMW_MAKE}
        -j4
        libluajit.a
        BUILDMODE=static
        "CC=${CMAKE_C_COMPILER}"
        "HOST_CC=${CMAKE_C_COMPILER}"
        "TARGET_AR=${CMAKE_AR} rcus"
        "TARGET_STRIP=:"
        "XCFLAGS=-fPIC ${luajit_flags}"
        "HOST_CFLAGS=${openmw_toolchain_linux}"
        "HOST_LDFLAGS=${openmw_toolchain_linux}"
    )
endif()
add_custom_command(
    OUTPUT
        "${luajit_archive}"
    BYPRODUCTS
        "${luajit_folder}/luajit.h"
    COMMAND
        ${CMAKE_COMMAND} -E rm -f "${luajit_archive}"
    COMMAND
        ${luajit_build}
    COMMAND
        ${CMAKE_COMMAND} -E sha256sum "${luajit_archive}"
    WORKING_DIRECTORY "${luajit_folder}"
    DEPENDS
        "${CMAKE_CURRENT_LIST_DIR}/luajit/plainudata.patch"
        "${luajit_folder}/lj_gc.c"
    COMMENT "Building LuaJIT"
    VERBATIM
)
add_custom_target(openmw-luajit DEPENDS "${luajit_archive}")
add_library(Lua::Lua STATIC IMPORTED)
set_target_properties(
    Lua::Lua
    PROPERTIES
        IMPORTED_LOCATION
            "${luajit_archive}"
        INTERFACE_INCLUDE_DIRECTORIES
            "${luajit_folder}"
)
target_link_libraries(
    Lua::Lua
    INTERFACE
        ${CMAKE_DL_LIBS}
        $<$<PLATFORM_ID:Linux>:m>
)
add_dependencies(Lua::Lua openmw-luajit)

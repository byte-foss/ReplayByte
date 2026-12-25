# ReplayByte SDK: find_package(replaybyte) package. Installed at <ReplayByte>/sdk/lib/cmake/replaybyte/.
# Provides the imported target replaybyte::replaybyte (replaybyte_core.dll with its import library and headers) and
# replaybyte_PACKAGE_DIR, the ReplayByte folder a client executable has to run from.
include_guard(GLOBAL)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(replaybyte_FOUND FALSE)
    set(replaybyte_NOT_FOUND_MESSAGE "replaybyte is x64 only")
    return()
endif()

get_filename_component(_replaybyte_sdk_dir "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
get_filename_component(replaybyte_PACKAGE_DIR "${_replaybyte_sdk_dir}/.." ABSOLUTE)

if(MSVC)
    set(_replaybyte_import_lib "${_replaybyte_sdk_dir}/lib/replaybyte_core.lib")
else()
    set(_replaybyte_import_lib "${_replaybyte_sdk_dir}/lib/libreplaybyte_core.dll.a")
endif()

foreach(_replaybyte_required IN ITEMS "${_replaybyte_import_lib}" "${_replaybyte_sdk_dir}/include/replaybyte/replaybyte.h"
                                   "${replaybyte_PACKAGE_DIR}/replaybyte_core.dll")
    if(NOT EXISTS "${_replaybyte_required}")
        set(replaybyte_FOUND FALSE)
        set(replaybyte_NOT_FOUND_MESSAGE "replaybyte package is incomplete: ${_replaybyte_required} is missing")
        return()
    endif()
endforeach()

if(NOT TARGET replaybyte::replaybyte)
    add_library(replaybyte::replaybyte SHARED IMPORTED)
    set_target_properties(replaybyte::replaybyte PROPERTIES
        IMPORTED_LOCATION "${replaybyte_PACKAGE_DIR}/replaybyte_core.dll"
        IMPORTED_IMPLIB "${_replaybyte_import_lib}"
        INTERFACE_INCLUDE_DIRECTORIES "${_replaybyte_sdk_dir}/include")
endif()

unset(_replaybyte_required)
unset(_replaybyte_import_lib)
unset(_replaybyte_sdk_dir)

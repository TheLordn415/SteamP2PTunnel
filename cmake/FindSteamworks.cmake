set(_steamworks_candidates)

if(STEAMWORKS_SDK_PATH)
    list(APPEND _steamworks_candidates "${STEAMWORKS_SDK_PATH}")
endif()

if(DEFINED ENV{STEAMWORKS_SDK_PATH})
    list(APPEND _steamworks_candidates "$ENV{STEAMWORKS_SDK_PATH}")
endif()

list(APPEND _steamworks_candidates "${PROJECT_SOURCE_DIR}/steamworks_sdk/sdk")

foreach(_candidate IN LISTS _steamworks_candidates)
    cmake_path(ABSOLUTE_PATH _candidate NORMALIZE OUTPUT_VARIABLE _candidate_absolute)
    if(EXISTS "${_candidate_absolute}/public/steam/steam_api.h"
       AND EXISTS "${_candidate_absolute}/redistributable_bin/win64/steam_api64.lib"
       AND EXISTS "${_candidate_absolute}/redistributable_bin/win64/steam_api64.dll")
        set(Steamworks_ROOT "${_candidate_absolute}")
        break()
    endif()
endforeach()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(
    Steamworks
    REQUIRED_VARS Steamworks_ROOT
    FAIL_MESSAGE "Steamworks SDK not found. Set STEAMWORKS_SDK_PATH or place it in steamworks_sdk/sdk."
)

if(Steamworks_FOUND AND NOT TARGET Steamworks::Steamworks)
    add_library(Steamworks::Steamworks SHARED IMPORTED)
    set_target_properties(Steamworks::Steamworks PROPERTIES
        IMPORTED_IMPLIB "${Steamworks_ROOT}/redistributable_bin/win64/steam_api64.lib"
        IMPORTED_LOCATION "${Steamworks_ROOT}/redistributable_bin/win64/steam_api64.dll"
        INTERFACE_INCLUDE_DIRECTORIES "${Steamworks_ROOT}/public"
        INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${Steamworks_ROOT}/public"
    )
endif()

mark_as_advanced(Steamworks_ROOT)

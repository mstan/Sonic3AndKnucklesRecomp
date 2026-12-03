cmake_minimum_required(VERSION 3.24)
set(GENESIS_RECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/segagenesisrecomp" CACHE PATH "Genesis engine checkout")
include("${GENESIS_RECOMP_ROOT}/cmake/GenesisTitle.cmake")
genesisrecomp_add_title(MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/title.json")

# Add the recipe tree as data dependencies of the manifest-declared headers.
# CONFIGURE_DEPENDS also discovers newly added files in nested recipe folders.
file(GLOB_RECURSE _campaign_recipe_inputs CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/trilogy/*.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/trilogy/*.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/trilogy/*.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/trilogy/*.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/megamix/*.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/megamix/*.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/megamix/*.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/megamix/*.png")
list(FILTER _campaign_recipe_inputs EXCLUDE REGEX "/(__pycache__|[.]cache|generated)/")
set(_campaign_targets Sonic3Recomp Sonic3KRecomp SonicAndKnucklesRecomp)
set(_campaign_prefixes sonic3 sonic3k sandk)
foreach(_campaign_index RANGE 0 2)
    list(GET _campaign_targets ${_campaign_index} _campaign_target)
    list(GET _campaign_prefixes ${_campaign_index} _campaign_prefix)
    if(TARGET ${_campaign_target})
        set(_campaign_header "${CMAKE_BINARY_DIR}/${_campaign_prefix}-campaign-identity/sonic3_campaign_fingerprint.h")
        add_custom_command(OUTPUT "${_campaign_header}" APPEND DEPENDS ${_campaign_recipe_inputs})
        # A shared dependency owner avoids independent game/test commands
        # racing to generate the same header during a parallel build.
        add_custom_target(${_campaign_target}_campaign_identity DEPENDS "${_campaign_header}")
        add_dependencies(${_campaign_target} ${_campaign_target}_campaign_identity)
    endif()
endforeach()

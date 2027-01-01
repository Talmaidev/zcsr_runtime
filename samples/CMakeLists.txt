# zcsr_runtime/samples — headless runtime samples.
# Each sample builds a UIM template through the runtime theme path and runs
# without a window. Not installed; not linked into the main runtime libraries.

set(ZCSR_RUNTIME_SAMPLES competitive_3d anime_open_world card tower_defense)
foreach(sample_id IN LISTS ZCSR_RUNTIME_SAMPLES)
    add_executable(zcsr_runtime_sample_${sample_id} sample_${sample_id}.c)
    target_link_libraries(zcsr_runtime_sample_${sample_id} PRIVATE
        zcsr_uim_templates zcsr_runtime_config)
    if(sample_id STREQUAL "competitive_3d")
        target_link_libraries(zcsr_runtime_sample_${sample_id} PRIVATE zcsr_competitive_3d)
    elseif(sample_id STREQUAL "anime_open_world")
        target_link_libraries(zcsr_runtime_sample_${sample_id} PRIVATE
            zcsr_open_world_quest zcsr_open_world_dialogue
            zcsr_open_world_inventory zcsr_open_world_party
            zcsr_open_world_interaction)
    elseif(sample_id STREQUAL "card")
        target_link_libraries(zcsr_runtime_sample_${sample_id} PRIVATE zcsr_card)
    elseif(sample_id STREQUAL "tower_defense")
        target_link_libraries(zcsr_runtime_sample_${sample_id} PRIVATE zcsr_tower_defense)
    endif()
    add_test(NAME runtime_sample_${sample_id} COMMAND zcsr_runtime_sample_${sample_id})
    set_tests_properties(runtime_sample_${sample_id} PROPERTIES TIMEOUT 30
        LABELS "module;runtime;sample")
endforeach()
if(TARGET zcsr_runtime_shell AND TARGET zcsr_uim_page_view AND TARGET zcsr_uim_widget_host)
    add_executable(zcsr_runtime_template_viewer template_viewer.c)
    target_link_libraries(zcsr_runtime_template_viewer PRIVATE
        zcsr_runtime_shell zcsr_uim_page_view zcsr_uim_widget_host zcsr_uim_templates
        zcsr_runtime_config zcsr_glrender)
endif()

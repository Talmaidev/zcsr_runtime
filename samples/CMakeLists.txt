# zcsr_runtime/samples — headless runtime samples.
# Each sample builds a UIM template through the runtime theme path and runs
# without a window. Not installed; not linked into the main runtime libraries.

set(ZCSR_RUNTIME_SAMPLES competitive_3d anime_open_world card tower_defense)
foreach(sample_id IN LISTS ZCSR_RUNTIME_SAMPLES)
    add_executable(zcsr_runtime_sample_${sample_id} sample_${sample_id}.c)
    target_link_libraries(zcsr_runtime_sample_${sample_id} PRIVATE
        zcsr_uim_templates zcsr_runtime_config)
    add_test(NAME runtime_sample_${sample_id} COMMAND zcsr_runtime_sample_${sample_id})
    set_tests_properties(runtime_sample_${sample_id} PROPERTIES TIMEOUT 30
        LABELS "module;runtime;sample")
endforeach()

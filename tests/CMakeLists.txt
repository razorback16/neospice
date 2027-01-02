option(NEOSPICE_DEBUG_COMPARE "Print margin diagnostics from compare functions" OFF)
if(NEOSPICE_DEBUG_COMPARE)
    add_compile_definitions(NEOSPICE_DEBUG_COMPARE)
endif()

include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

include(GoogleTest)
include(reference_models.cmake)


add_executable(neospice_tests
    unit/test_matrix.cpp
    unit/test_amd.cpp
    unit/test_btf.cpp
    unit/test_event_registry.cpp
    unit/test_event_types.cpp
    unit/test_event_kernel.cpp
    unit/test_event_replay.cpp
    unit/test_mif_analog_load.cpp
    unit/test_hybrid_replay.cpp
    unit/test_event_op.cpp
    unit/test_event_elaborate.cpp
    unit/test_event_result.cpp
    unit/test_dc_sweep_events.cpp
    unit/test_ac_events.cpp
    unit/test_event_other_analyses.cpp
    unit/test_eprint.cpp
    unit/test_event_analysis_output.cpp
    unit/test_event_models_gates.cpp
    unit/test_event_models_seq.cpp
    unit/test_event_models_osc.cpp
    unit/test_event_models_files.cpp
    unit/test_event_models_lut_pwm.cpp
    unit/test_event_models_real.cpp
    unit/test_trace_writer.cpp
    unit/test_evt_trace_analysis_kinds.cpp
    unit/test_run_files.cpp
    unit/test_tran_event_hooks.cpp
    unit/test_tran_replay.cpp
    unit/test_transient_events.cpp
    unit/test_transient_event_output.cpp
    unit/test_event_models_tristate.cpp
    unit/test_udevices_api.cpp
    unit/test_udevices_decks.cpp
    unit/test_udevices_golden.cpp
    unit/test_udevice_stage.cpp
    unit/test_udevices_dhi_correction.cpp
    unit/test_neo_solver.cpp
    unit/test_parallel_load.cpp
    unit/test_replay_threads.cpp
    unit/test_frequency_sweep.cpp
    unit/test_load_memo.cpp
    unit/test_ngspice_names.cpp
    unit/test_replay_groups.cpp
    unit/test_compact_ordering.cpp
    unit/test_amd_lu.cpp
    unit/test_solver_select.cpp
    unit/test_resistor.cpp
    unit/test_vsource.cpp
    unit/test_isource.cpp
    unit/test_capacitor.cpp
    unit/test_inductor.cpp
    unit/test_gear.cpp
    unit/test_timestep.cpp
    unit/test_diode.cpp
    unit/test_circuit.cpp
    unit/test_device_load_order.cpp
    unit/test_convergence.cpp
    unit/test_node_classify.cpp
    unit/test_gain_homotopy.cpp
    unit/test_tokenizer.cpp
    unit/test_parser.cpp
    unit/test_ako.cpp
    unit/test_parser_mosfet.cpp
    unit/test_mos_element_params.cpp
    unit/test_transient.cpp
    unit/test_ac.cpp
    unit/test_comparator.cpp
    unit/test_ngspice_lib.cpp
    unit/test_paired_measurement.cpp
    unit/test_tlv3201_validation.cpp
    unit/test_diagnostic_sampling.cpp
    unit/test_oscillator_comparator.cpp
    unit/test_api.cpp
    unit/test_sim_status.cpp
    unit/test_sim_status_enriched.cpp
    unit/test_raw_writer.cpp
    unit/test_ngspice_compare.cpp
    unit/test_dctran47_compare.cpp
    unit/test_asrc_factor_compare.cpp
    unit/test_behavioral_passive_compare.cpp
    unit/test_nodeset_ic_compare.cpp
    unit/test_cktop_policy_compare.cpp
    unit/test_analysis_order_compare.cpp
    unit/test_analysis_raw_compare.cpp
    unit/test_random_sources_compare.cpp
    unit/test_card_values_compare.cpp
    unit/test_noopac_compare.cpp
    unit/test_bsim4v7_ucb_setup.cpp
    unit/test_bsim4v7_shim_load_fields.cpp
    unit/test_device_state_interface.cpp
    unit/test_bsim4v7_shim_matrix.cpp
    unit/test_bsim4v7_ucb_load.cpp
    unit/test_circuit_state_allocation.cpp
    unit/test_circuit_state_rotation.cpp
    unit/test_newton_init_mode_flip.cpp
    unit/test_bsim4v7_niintegrate.cpp
    unit/test_sim_options_temp_plumbing.cpp
    unit/test_internal_nodes.cpp
    unit/test_bsim4v7_ac.cpp
    unit/test_bsim4v7_trunc.cpp
    unit/test_bsim4v7_cvtest.cpp
    unit/test_bsim4v7_query.cpp
    unit/test_vcvs.cpp
    unit/test_vccs.cpp
    unit/test_ccvs.cpp
    unit/test_cccs.cpp
    unit/test_dc_sweep.cpp
    unit/test_save_filter.cpp
    unit/test_expression.cpp
    unit/test_expression_random.cpp
    unit/test_subcircuit.cpp
    unit/test_subcircuit_expand.cpp
    unit/test_xspice_a_card.cpp
    unit/test_xspice_analog_support.cpp
    unit/test_xspice_analog_functions.cpp
    unit/test_xspice_analog_state.cpp
    unit/test_xspice_analog_tables.cpp
    unit/test_xspice_analog_switches.cpp
    unit/test_xspice_analog_sources.cpp
    unit/test_xspice_analog_xtradev.cpp
    unit/test_external_code.cpp
    unit/test_auto_bridge_compare.cpp
    unit/test_temp_card.cpp
    unit/test_control_card_values.cpp
    unit/test_shunt_options.cpp
    unit/test_xspice_analog_tlines.cpp
    unit/test_xspice_analog_table_models.cpp
    unit/test_xspice_analog_spice2poly.cpp
    unit/test_include.cpp
    unit/test_lib.cpp
    unit/test_pdk_integration.cpp
    unit/test_bjt.cpp
    unit/test_coupled_inductor.cpp
    unit/test_tline.cpp
    unit/test_ltra.cpp
    unit/test_jfet.cpp
    unit/test_switch.cpp
    unit/test_noise.cpp
    unit/test_noise_flicker.cpp
    unit/test_noise_temp.cpp
    unit/test_noise_sources47.cpp
    unit/test_bjt_jfet_noise.cpp
    unit/test_bsim4v7_noise.cpp
    unit/test_fourier.cpp
    unit/test_measure.cpp
    unit/test_output.cpp
    unit/test_options.cpp
    unit/test_nonlinear_sources.cpp
    unit/test_bordodynov_parser.cpp
    unit/test_asrc.cpp
    unit/test_ths4131.cpp
    unit/test_tf.cpp
    unit/test_tf_compare.cpp
    unit/test_sens.cpp
    unit/test_gradient.cpp
    unit/test_incremental.cpp
    unit/test_pz.cpp
    unit/test_step.cpp
    unit/test_parallel_sweep.cpp
    unit/test_study_reuse.cpp
    unit/test_ringing.cpp
    unit/test_introspection.cpp
    unit/test_handles.cpp
    unit/test_circuit_typed.cpp
    unit/test_circuit_semiconductor.cpp
    unit/test_measure_utils.cpp
    unit/test_kicad_lm358_ns.cpp
    unit/test_kicad_bc547a.cpp
    unit/test_kicad_opa1632.cpp
    unit/test_api_integration.cpp
    unit/test_node_damping.cpp
    unit/test_dead_node_pin.cpp
    unit/test_true_gmin.cpp
    unit/test_reorder_pivot.cpp
    unit/test_topology.cpp
    unit/test_src_fact.cpp
    unit/test_adaptive_ptc.cpp
    unit/test_ngspice47_audit.cpp
    unit/test_input_error_parity.cpp
    unit/test_numparam_function_parity.cpp
    unit/test_ngbehavior_modes.cpp
    unit/test_options_scale_compare.cpp
    unit/test_mos_binning_compare.cpp
    unit/test_native_passive47.cpp
    unit/test_tra47.cpp
    unit/test_ltra47.cpp
    unit/test_cpl.cpp
    unit/test_txl.cpp
    unit/test_urc.cpp
    framework/ngspice_runner.cpp
    framework/comparator.cpp
    framework/evt_trace.cpp
    framework/model_replay.cpp
    framework/tran_replay.cpp
)

target_link_directories(neospice_tests PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(neospice_tests PRIVATE
    gtest_main
    neospice_lib
    ${NGSPICE_LIBRARIES}
)

target_include_directories(neospice_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${NGSPICE_INCLUDE_DIRS}
)

target_compile_definitions(neospice_tests PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits"
    NEOSPICE_CLI_PATH="${CMAKE_BINARY_DIR}/neospice"
)

# The program and the shared library of the d_process and d_cosim tests. They
# use only event/cosim.h, so ngspice 47 runs the same files.
add_executable(neospice_test_process external/process_program.cpp)
add_library(neospice_test_cosim MODULE external/cosim_library.cpp)
target_include_directories(neospice_test_cosim PRIVATE ${PROJECT_SOURCE_DIR}/src)
add_dependencies(neospice_tests neospice_test_process neospice_test_cosim)
target_compile_definitions(neospice_tests PRIVATE
    NEOSPICE_TEST_PROCESS="$<TARGET_FILE:neospice_test_process>"
    NEOSPICE_TEST_COSIM="$<TARGET_FILE:neospice_test_cosim>")

# U-device translator golden test: gzip text goldens and the KiCad corpus.
find_package(ZLIB)
set(NEOSPICE_KICAD_MODELS_DIR "${PROJECT_SOURCE_DIR}/third_party/KiCad-Spice-Library/Models"
    CACHE PATH "KiCad-Spice-Library Models directory for the U-device golden test")
target_compile_definitions(neospice_tests PRIVATE
    NEOSPICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    NEOSPICE_KICAD_MODELS_DIR="${NEOSPICE_KICAD_MODELS_DIR}")
if(ZLIB_FOUND)
    target_link_libraries(neospice_tests PRIVATE ZLIB::ZLIB)
    target_compile_definitions(neospice_tests PRIVATE NEOSPICE_HAVE_ZLIB=1)
endif()

gtest_discover_tests(neospice_tests)

# Digital reference gate (tools/compare_digital_reference.py) on the fixed
# subset tests/regression/digital_reference_subset.txt. It needs the KiCad
# corpus and the frozen inputs (third_party/mixed-signal-baseline), so it is
# opt-in and labelled: -DNEOSPICE_DIGITAL_REFERENCE_GATE=ON, ctest -L digital_reference.
# In a checkout without its own third_party, such as a git worktree, set
# NEOSPICE_KICAD_MODELS_DIR and NEOSPICE_DIGITAL_REFERENCE_MANIFEST.
# The neospice target is defined after this directory, so only the generator expression names it;
# pass -DPython3_EXECUTABLE=<python with numpy> (the comparison tools import numpy).
option(NEOSPICE_DIGITAL_REFERENCE_GATE "Register the digital reference subset gate" OFF)
set(NEOSPICE_DIGITAL_REFERENCE_MANIFEST
    "${PROJECT_SOURCE_DIR}/third_party/mixed-signal-baseline/kicad-inputs/manifest.json"
    CACHE FILEPATH "Frozen KiCad input manifest for the digital reference gate")
if(NEOSPICE_DIGITAL_REFERENCE_GATE)
    foreach(input NEOSPICE_KICAD_MODELS_DIR NEOSPICE_DIGITAL_REFERENCE_MANIFEST)
        if(NOT EXISTS "${${input}}")
            message(FATAL_ERROR "NEOSPICE_DIGITAL_REFERENCE_GATE needs ${input}: ${${input}} does not exist")
        endif()
    endforeach()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME digital_reference_subset
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/compare_digital_reference.py
            --cli $<TARGET_FILE:neospice>
            --corpus ${NEOSPICE_KICAD_MODELS_DIR} --manifest ${NEOSPICE_DIGITAL_REFERENCE_MANIFEST}
            --case-list ${CMAKE_CURRENT_SOURCE_DIR}/regression/digital_reference_subset.txt --jobs 4)
    set_tests_properties(digital_reference_subset PROPERTIES LABELS digital_reference TIMEOUT 900)
    # The transient gate (tools/compare_transient_reference.py) on the fixed subset
    # tests/regression/digital_transient_subset.txt: 15 of the 150 transient reference
    # cases and every dedicated fixture and example of tests/circuits/mixed_signal/tran.
    # It needs the ngspice 47 goldens and the pinned KiCad corpus; no reference run.
    add_test(NAME digital_transient_subset
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/compare_transient_reference.py
            --cli $<TARGET_FILE:neospice>
            --corpus ${NEOSPICE_KICAD_MODELS_DIR}
            --subset ${CMAKE_CURRENT_SOURCE_DIR}/regression/digital_transient_subset.txt --jobs 4)
    set_tests_properties(digital_transient_subset PROPERTIES LABELS digital_reference TIMEOUT 900)
    # The event .dc, AC and noise gate (tools/compare_analysis_reference.py) on the fixed
    # subset tests/regression/digital_analysis_subset.txt: 15 dc_reference, 5 ac_reference
    # and 3 noise_reference cases and every deck of tests/circuits/mixed_signal/analyses.
    # It needs the ngspice 47 goldens and the pinned KiCad corpus; no reference run.
    add_test(NAME digital_analysis_subset
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/compare_analysis_reference.py
            --cli $<TARGET_FILE:neospice>
            --set dc --set ac --set noise --set order --set eprint --set defects
            --set dc_reference --set ac_reference --set noise_reference
            --corpus ${NEOSPICE_KICAD_MODELS_DIR}
            --subset ${CMAKE_CURRENT_SOURCE_DIR}/regression/digital_analysis_subset.txt --jobs 4)
    set_tests_properties(digital_analysis_subset PROPERTIES LABELS digital_reference TIMEOUT 900)
endif()

# Per-device comparison tests
add_subdirectory(devices/asrc)
add_subdirectory(devices/bjt)
add_subdirectory(devices/bsim3)
add_subdirectory(devices/bsim3v0)
add_subdirectory(devices/bsim3v1)
add_subdirectory(devices/bsim4)
add_subdirectory(devices/bsim4v5)
add_subdirectory(devices/bsim4v6)
add_subdirectory(devices/bsim4v7)
add_subdirectory(devices/dio)
add_subdirectory(devices/hfet1)
add_subdirectory(devices/hfet2)
add_subdirectory(devices/ltra)
add_subdirectory(devices/mes)
add_subdirectory(devices/mesa)
add_subdirectory(devices/mos1)
add_subdirectory(devices/mos2)
add_subdirectory(devices/jfet)
add_subdirectory(devices/jfet2)
add_subdirectory(devices/mos3)
add_subdirectory(devices/mos6)
add_subdirectory(devices/bsim1)
add_subdirectory(devices/bsim2)
add_subdirectory(devices/soi3)
add_subdirectory(devices/mos9)
add_subdirectory(devices/vbic)
add_subdirectory(devices/hicum2)
add_subdirectory(devices/bsim3v32)
add_subdirectory(devices/hisim2)
add_subdirectory(devices/hisimhv)
add_subdirectory(devices/hisimhv1)
add_subdirectory(devices/mos_default_wl)
add_subdirectory(devices/bsimsoi)
add_subdirectory(devices/bsim3soipd)
add_subdirectory(devices/bsim3soifd)
add_subdirectory(devices/bsim3soidd)
add_subdirectory(devices/vdmos)
add_subdirectory(devices/self_heating)

# Required corpus regression; its PSpice mode stays in its own process.
add_executable(test_rff70n06 unit/test_rff70n06.cpp framework/ngspice_runner.cpp)
target_link_directories(test_rff70n06 PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(test_rff70n06 PRIVATE neospice_lib GTest::gtest_main ${NGSPICE_LIBRARIES})
target_include_directories(test_rff70n06 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${NGSPICE_INCLUDE_DIRS})
target_compile_definitions(test_rff70n06 PRIVATE
    TEST_RFF70N06_CIRCUIT="${CMAKE_CURRENT_BINARY_DIR}/generated/rff70n06_op.cir")
gtest_discover_tests(test_rff70n06)

# Netlist-reading comparisons in PSpice compatibility mode (process-global).
add_executable(test_parser_psa_compare unit/test_parser_psa_compare.cpp
    framework/ngspice_runner.cpp framework/comparator.cpp)
target_link_directories(test_parser_psa_compare PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(test_parser_psa_compare PRIVATE neospice_lib GTest::gtest_main ${NGSPICE_LIBRARIES})
target_include_directories(test_parser_psa_compare PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${NGSPICE_INCLUDE_DIRS})
target_compile_definitions(test_parser_psa_compare PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits")
gtest_discover_tests(test_parser_psa_compare)

# Operating-point harness: ordered columns, zero-column plots, plot selection
# by name, and the separate operation record (process-global ngspice state).
add_executable(test_ngspice_harness unit/test_ngspice_harness.cpp
    framework/ngspice_runner.cpp)
target_link_directories(test_ngspice_harness PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(test_ngspice_harness PRIVATE neospice_lib GTest::gtest_main ${NGSPICE_LIBRARIES})
target_include_directories(test_ngspice_harness PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${NGSPICE_INCLUDE_DIRS})
target_compile_definitions(test_ngspice_harness PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits")
gtest_discover_tests(test_ngspice_harness)

# OPtran comparisons in PSpice compatibility mode (process-global).
add_executable(test_optran_psa_compare unit/test_optran_psa_compare.cpp
    framework/ngspice_runner.cpp framework/comparator.cpp)
target_link_directories(test_optran_psa_compare PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(test_optran_psa_compare PRIVATE neospice_lib GTest::gtest_main ${NGSPICE_LIBRARIES})
target_include_directories(test_optran_psa_compare PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${NGSPICE_INCLUDE_DIRS})
gtest_discover_tests(test_optran_psa_compare)

# Performance benchmarks (requires: apt install libngspice0-dev)
add_executable(bench_ths4131
    bench/bench_ths4131.cpp
    framework/comparator.cpp
    framework/ngspice_runner.cpp
)

target_link_directories(bench_ths4131 PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(bench_ths4131 PRIVATE neospice_lib ${NGSPICE_LIBRARIES})
target_include_directories(bench_ths4131 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${NGSPICE_INCLUDE_DIRS})
target_compile_definitions(bench_ths4131 PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits"
)

add_executable(bench_comprehensive
    bench/bench_comprehensive.cpp
    framework/comparator.cpp
    framework/ngspice_runner.cpp
)
target_link_directories(bench_comprehensive PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(bench_comprehensive PRIVATE neospice_lib ${NGSPICE_LIBRARIES})
target_include_directories(bench_comprehensive PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${NGSPICE_INCLUDE_DIRS})
target_compile_definitions(bench_comprehensive PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits"
)

add_executable(bench_tlv3201
    bench/bench_tlv3201.cpp
    framework/ngspice_runner.cpp
    framework/comparator.cpp
)
target_link_directories(bench_tlv3201 PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(bench_tlv3201 PRIVATE neospice_lib ${NGSPICE_LIBRARIES})
target_include_directories(bench_tlv3201 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${NGSPICE_INCLUDE_DIRS})
target_compile_definitions(bench_tlv3201 PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits"
)

add_executable(debug_tlv3201
    bench/debug_tlv3201.cpp
)
target_link_libraries(debug_tlv3201 PRIVATE neospice_lib)
target_include_directories(debug_tlv3201 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(debug_tlv3201 PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits"
)

# Many-sample study throughput (neospice side of tools/run_study_benchmark.py).
add_executable(bench_study
    bench/bench_study.cpp
)
target_link_libraries(bench_study PRIVATE neospice_lib)

add_executable(bench_neo_solver
    bench/bench_neo_solver.cpp
)
target_link_libraries(bench_neo_solver PRIVATE neospice_lib)
target_include_directories(bench_neo_solver PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Solver-throughput benchmark: measures solve time isolated from parse time on
# large, scalable in-memory circuits. neospice-only (no ngspice dependency).
# Not registered with ctest -- benchmarks must not gate CI.
add_executable(bench_solver_throughput
    bench/bench_solver_throughput.cpp
)
target_link_libraries(bench_solver_throughput PRIVATE neospice_lib)
target_include_directories(bench_solver_throughput PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(bench_solver_throughput PRIVATE
    TEST_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits"
)

# Ordering spike: measures LU fill (natural vs neospice's amd_ordering) and a
# representative no-pivot factor-time estimate vs the production Markowitz
# solver. neospice-only, not registered with ctest (a measurement spike).
# amd.cpp/btf.cpp are now part of neospice_lib, so link the lib (do NOT
# recompile core/amd.cpp here to avoid duplicate-symbol/ODR issues).
add_executable(bench_ordering_spike
    bench/bench_ordering_spike.cpp
)
target_link_libraries(bench_ordering_spike PRIVATE neospice_lib)
target_include_directories(bench_ordering_spike PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Optional bridge from the browser gallery to the existing ngspice 47 comparators.
# Build explicitly; npm run test:gallery drives this executable with WASM results.
add_executable(neospice_gallery_reference EXCLUDE_FROM_ALL
    wasm/gallery_reference.cpp framework/ngspice_runner.cpp framework/comparator.cpp)
target_include_directories(neospice_gallery_reference PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${NGSPICE_INCLUDE_DIRS})
target_link_directories(neospice_gallery_reference PRIVATE ${NGSPICE_LIBRARY_DIRS})
target_link_libraries(neospice_gallery_reference PRIVATE neospice_lib ${NGSPICE_LIBRARIES})

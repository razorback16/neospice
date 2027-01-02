# Auto-discover device subdirectories (each must define <dirname>_obj OBJECT library)
file(GLOB _device_dirs RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/devices
     ${CMAKE_CURRENT_SOURCE_DIR}/devices/*/CMakeLists.txt)
set(NEOSPICE_DEVICE_OBJECTS "")
set(NEOSPICE_DEVICE_NAMES "")
foreach(_cmake_file IN LISTS _device_dirs)
    get_filename_component(_dev_dir ${_cmake_file} DIRECTORY)
    add_subdirectory(devices/${_dev_dir})
    target_include_directories(${_dev_dir}_obj PUBLIC
        ${PROJECT_SOURCE_DIR}/src
        ${PROJECT_SOURCE_DIR}/include
    )
    list(APPEND NEOSPICE_DEVICE_OBJECTS $<TARGET_OBJECTS:${_dev_dir}_obj>)
    list(APPEND NEOSPICE_DEVICE_NAMES ${_dev_dir})
endforeach()
set(NEOSPICE_DEVICE_NAMES "${NEOSPICE_DEVICE_NAMES}" PARENT_SCOPE)

if(EMSCRIPTEN)
    set(_PZ_SOURCE core/pz_unavailable.cpp)
else()
    set(_PZ_SOURCE core/pz.cpp)
endif()

add_library(neospice_lib
    core/types.cpp
    core/matrix.cpp
    core/amd.cpp
    core/btf.cpp
    core/neo_solver.cpp
    core/amd_lu_solver.cpp
    core/make_solver.cpp
    solver/matrix.cpp
    solver/build.cpp
    solver/factor.cpp
    solver/order.cpp
    solver/solve.cpp
    solver/utils.cpp
    solver/output.cpp
    core/circuit.cpp
    core/newton.cpp
    core/frequency_sweep.cpp
    core/parallel_load.cpp
    core/replay_schedule.cpp
    core/thread_team.cpp
    core/convergence.cpp
    core/node_classify.cpp
    core/dc.cpp
    core/dc_sweep_events.cpp
    core/ac_events.cpp
    core/topology.cpp
    core/tf.cpp
    core/sens.cpp
    core/gradient.cpp
    core/transient.cpp
    core/tran_event_hooks.cpp
    core/transient_events.cpp
    core/ngspice_vectors.cpp
    core/ac.cpp
    core/noise.cpp
    ${_PZ_SOURCE}
    core/fourier.cpp
    core/measure.cpp
    core/timestep.cpp
    devices/resistor.cpp
    devices/switch.cpp
    devices/green_fft.cpp
    devices/random_waveform.cpp
    devices/vsource.cpp
    devices/isource.cpp
    devices/vcvs.cpp
    devices/vccs.cpp
    devices/vcvs_nonlinear.cpp
    devices/vccs_nonlinear.cpp
    devices/xspice_pwl.cpp
    devices/xspice_xfer.cpp
    devices/ccvs.cpp
    devices/cccs.cpp
    devices/ccvs_nonlinear.cpp
    devices/cccs_nonlinear.cpp
    devices/capacitor.cpp
    devices/inductor.cpp
    devices/coupled_inductor.cpp
    devices/tline.cpp
    devices/ltra.cpp
    devices/cpl.cpp
    devices/txl.cpp
    devices/urc.cpp
    devices/device_registry.cpp
    devices/mosfet_common.cpp
    devices/bjt_common.cpp
    devices/jfet_common.cpp
    devices/hfet_common.cpp

    parser/tokenizer.cpp
    parser/expression.cpp
    parser/model_cards.cpp
    parser/mos_binning.cpp
    parser/subcircuit_expand.cpp
    parser/string_params.cpp
    parser/conditionals.cpp
    parser/meas_current.cpp
    parser/passive_compat.cpp
    parser/temper_params.cpp
    parser/netlist_parser.cpp
    parser/xspice_a_card.cpp
    parser/xspice_lowered_specs.cpp
    event/models/ifspec_tables.cpp
    event/models/registry.cpp
    event/types.cpp
    event/kernel.cpp
    event/model.cpp
    event/mif_analog_load.cpp
    event/mif_noise.cpp
    event/event_op.cpp
    event/trace_writer.cpp
    event/elaborate.cpp
    event/event_result.cpp
    event/eprint.cpp
    event/run_files.cpp
    event/cm_file.cpp
    event/external_code.cpp
    event/models/digital/factory.cpp
    event/models/digital/adc_bridge.cpp
    event/models/digital/dac_bridge.cpp
    event/models/digital/bidi_bridge.cpp
    event/models/digital/d_buffer.cpp
    event/models/digital/d_inverter.cpp
    event/models/digital/d_and.cpp
    event/models/digital/d_nand.cpp
    event/models/digital/d_or.cpp
    event/models/digital/d_nor.cpp
    event/models/digital/d_xor.cpp
    event/models/digital/d_xnor.cpp
    event/models/digital/d_tristate.cpp
    event/models/digital/d_pullup.cpp
    event/models/digital/d_pulldown.cpp
    event/models/digital/d_open_c.cpp
    event/models/digital/d_open_e.cpp
    event/models/digital/d_dff.cpp
    event/models/digital/d_jkff.cpp
    event/models/digital/d_dlatch.cpp
    event/models/digital/d_srlatch.cpp
    event/models/digital/d_tff.cpp
    event/models/digital/d_srff.cpp
    event/models/digital/d_osc.cpp
    event/models/digital/d_source.cpp
    event/models/digital/d_state.cpp
    event/models/digital/d_ram.cpp
    event/models/digital/d_fdiv.cpp
    event/models/digital/d_lut.cpp
    event/models/digital/d_genlut.cpp
    event/models/digital/d_pwm.cpp
    event/models/digital/d_process.cpp
    event/models/digital/d_cosim.cpp
    event/models/xtraevt/d_to_real.cpp
    event/models/xtraevt/real_delay.cpp
    event/models/xtraevt/real_gain.cpp
    event/models/xtraevt/real_to_v.cpp
    parser/freq_card.cpp
    parser/front_end_variables.cpp
    parser/udevice_stage.cpp
    parser/udevices_dhi_correction.cpp
    parser/udevices/context.cpp
    parser/udevices/instance.cpp
    parser/udevices/timing.cpp
    parser/udevices/translate.cpp
    parser/udevices/driver.cpp
    parser/udevices/logicexp.cpp
    api/neospice.cpp
    api/sweep.cpp
    api/circuit_typed.cpp
    api/circuit_include.cpp
    api/measure_utils.cpp
    output/raw_writer.cpp
    output/output.cpp
    ${NEOSPICE_DEVICE_OBJECTS}
)

target_include_directories(neospice_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
)

if(NOT EMSCRIPTEN)
target_include_directories(neospice_lib PRIVATE
    ${SLEEF_INCLUDE_DIR}
)

target_link_libraries(neospice_lib PUBLIC
    Threads::Threads
    PkgConfig::OPENBLAS
    ${SLEEF_LIBRARY}
    ${CMAKE_DL_LIBS}
)

if(OpenMP_CXX_FOUND)
    target_link_libraries(neospice_lib PUBLIC OpenMP::OpenMP_CXX)
endif()
endif()

# One file per code model (models.def lists them), plus the device.
file(GLOB _xspice_analog_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
add_library(xspice_analog_obj OBJECT ${_xspice_analog_sources})

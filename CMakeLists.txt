add_library(ffgl-plugin-feedback-fractal-slit STATIC)
add_library(ffgl::plugin::feedback_fractal_slit ALIAS ffgl-plugin-feedback-fractal-slit)
target_sources(ffgl-plugin-feedback-fractal-slit PRIVATE FFGLFeedbackFractalSlit.h FFGLFeedbackFractalSlit.cpp)
target_link_libraries(ffgl-plugin-feedback-fractal-slit PRIVATE ffgl::sdk)

install(
    TARGETS     ffgl-plugin-feedback-fractal-slit
    EXPORT      ffgl--plugin-feedback-fractal-slit-targets
    DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

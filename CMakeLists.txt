cmake_minimum_required(VERSION 3.25)
project(nienna LANGUAGES C CXX)

if(NOT DEFINED ENV{VULKAN_SDK})
    message(FATAL_ERROR "VULKAN_SDK is not set; source the Vulkan SDK's setup-env.sh first")
endif()

find_package(Vulkan 1.4 REQUIRED)
find_package(slang REQUIRED)
find_package(SDL3 REQUIRED)
find_package(fmt REQUIRED)
find_package(glm REQUIRED)

# KTX-Software caches this as ON, which would make fastgltf shared from the second configure
set(BUILD_SHARED_LIBS OFF)

add_subdirectory(third_party/fastgltf SYSTEM)
add_subdirectory(third_party/CLI11 SYSTEM)
add_subdirectory(third_party/meshoptimizer SYSTEM)
add_subdirectory(third_party/KTX-Software/lib ktx SYSTEM)

option(TRACY_ENABLE "" OFF)
option(TRACY_ON_DEMAND "" ON)
add_subdirectory(third_party/tracy SYSTEM)

file(GLOB IMGUI_SOURCES third_party/imgui/*.cpp)

add_executable(nienna
    src/AABB.cpp
    src/Allocator.cpp
    src/Animation.cpp
    src/BrdfTable.cpp
    src/Command.cpp
    src/DescriptorHeap.cpp
    src/Device.cpp
    src/DeviceEnvironment.cpp
    src/DynamicBuffer.cpp
    src/Environment.cpp
    src/FrameClock.cpp
    src/FrameGeometry.cpp
    src/FrameRing.cpp
    src/GltfLoader.cpp
    src/ImGuiLayer.cpp
    src/InputAction.cpp
    src/InputState.cpp
    src/Instance.cpp
    src/PhysicalDevice.cpp
    src/DeviceAsset.cpp
    src/Presentation.cpp
    src/RenderCore.cpp
    src/RenderTarget.cpp
    src/Renderer.cpp
    src/SceneInstance.cpp
    src/Shader.cpp
    src/Surface.cpp
    src/Swapchain.cpp
    src/Utility.cpp
    src/VertexPacking.cpp
    src/Window.cpp
    src/main.cpp
    src/stb_image.cpp
    src/vma.cpp
    ${IMGUI_SOURCES}
    third_party/imgui/backends/imgui_impl_vulkan.cpp
    third_party/imgui/backends/imgui_impl_sdl3.cpp
)

target_compile_features(nienna PRIVATE cxx_std_26)

target_compile_options(nienna PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wold-style-cast
    -Wcast-qual
    -Wuseless-cast
    -Wmissing-declarations
    -Wduplicated-cond
    -Wduplicated-branches
    -Wlogical-op
    -Wformat=2
    -Wextra-semi
    -Wredundant-decls
    -Wzero-as-null-pointer-constant
    -Wconversion
    -Wsign-conversion
    -Wdouble-promotion
    -Wswitch-enum
)

set_source_files_properties(
    ${IMGUI_SOURCES}
    third_party/imgui/backends/imgui_impl_vulkan.cpp
    third_party/imgui/backends/imgui_impl_sdl3.cpp
    PROPERTIES COMPILE_OPTIONS -w
)

# Tracy's calibrated-context constructor trips -Wmaybe-uninitialized once inlined into Renderer
if(TRACY_ENABLE)
    set_source_files_properties(
        src/Renderer.cpp
        PROPERTIES COMPILE_OPTIONS -Wno-maybe-uninitialized
    )
endif()

target_compile_definitions(nienna PRIVATE
    VULKAN_HPP_HANDLE_ERROR_OUT_OF_DATE_AS_SUCCESS
    VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
    VULKAN_HPP_NO_UNION_CONSTRUCTORS
)

target_include_directories(nienna PRIVATE
    include
)

target_include_directories(nienna SYSTEM PRIVATE
    third_party/imgui
    third_party/imgui/backends
    third_party/VulkanMemoryAllocator-Hpp/include
    $ENV{VULKAN_SDK}/include/vma
    third_party/stb
)

target_link_libraries(nienna PRIVATE
    Vulkan::Vulkan
    SDL3::SDL3
    fastgltf::fastgltf
    fmt::fmt
    CLI11::CLI11
    meshoptimizer
    Tracy::TracyClient
    glm::glm
    ktx
)

set(SHADER_SOURCES
    shaders/shader.slang
    shaders/mesh_basepass.slang
    shaders/morph_skin.slang
    shaders/background.slang
    shaders/brdf_table.slang
)
list(TRANSFORM SHADER_SOURCES PREPEND ${CMAKE_SOURCE_DIR}/)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(SLANG_DEBUG_FLAGS -g3 -O0)
endif()
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/_autogen)
foreach(SHADER ${SHADER_SOURCES})
    get_filename_component(SHADER_NAME ${SHADER} NAME)
    set(OUTPUT_FILE ${CMAKE_BINARY_DIR}/_autogen/${SHADER_NAME}.spv)
    add_custom_command(
        OUTPUT ${OUTPUT_FILE}
        COMMAND ${SLANG_EXECUTABLE}
            -I ${CMAKE_SOURCE_DIR}/include
            -profile spirv_1_6
            -target spirv
            -force-glsl-scalar-layout
            -fvk-use-entrypoint-name
            -capability spvDescriptorHeapEXT
            ${SLANG_DEBUG_FLAGS}
            -depfile ${OUTPUT_FILE}.d
            -o ${OUTPUT_FILE} ${SHADER}
        MAIN_DEPENDENCY ${SHADER}
        DEPFILE ${OUTPUT_FILE}.d
        VERBATIM
    )
    target_sources(nienna PRIVATE ${OUTPUT_FILE})
endforeach()

include(FetchContent)
include(CheckIncludeFile)
include(${LUNA_SOURCE_DIR}/cmake/utils.cmake)

function(findDependencies)
    makePackageAvailable(https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git v3.*.* VulkanMemoryAllocator)

    if (NOT TARGET Vulkan::Headers)
        if (TARGET Vulkan-Headers)
            add_library(Vulkan::Headers ALIAS Vulkan-Headers)
        else ()
            makePackageAvailable(https://github.com/KhronosGroup/Vulkan-Headers.git vulkan-sdk-1.4.*.* VulkanHeaders)
        endif ()
    endif ()
    set(VOLK_PULL_IN_VULKAN OFF)
    makePackageAvailable(https://github.com/zeux/volk.git vulkan-sdk-1.4.*.* volk)
    makePackageAvailable(https://github.com/KhronosGroup/Vulkan-Utility-Libraries.git vulkan-sdk-1.4.*.* UtilityLibraries)

    target_link_libraries(Luna PUBLIC volk::volk_headers GPUOpen::VulkanMemoryAllocator Vulkan::SafeStruct Vulkan::Headers)

    if (LUNA_DEFINE_VK_NO_PROTOTYPES)
        target_compile_options(Luna PUBLIC $<IF:$<OR:$<COMPILE_LANG_AND_ID:C,MSVC>,$<COMPILE_LANG_AND_ID:CXX,MSVC>>,/DVK_NO_PROTOTYPES,-DVK_NO_PROTOTYPES>)
    endif ()

    disableOptions(ENABLE_GLSLANG_BINARIES ENABLE_HLSL ENABLE_OPT)
    enableOptions(ENABLE_RTTI ENABLE_SPIRV)
    makePackageAvailable(https://github.com/KhronosGroup/glslang.git 16.7.* glslang)
    target_link_libraries(Luna PRIVATE glslang::glslang glslang::SPIRV glslang::glslang-default-resource-limits)
endfunction()

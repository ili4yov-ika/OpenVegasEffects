cmake_minimum_required(VERSION 3.21)
project(OpenVegasTextPanelTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Test Svg Xml OpenGL Sql)
include(../cmake/LayeredImages.cmake)
add_executable(textpanel_regression textpanel_regression.cpp
    ../ui/panels/Text.ui
    ../resources/icons.qrc ../src/ui/TextPanel.cpp ../src/ui/TextPanel.h ../src/ui/Theme.cpp
    ../src/ui/TextSettingsDialog.cpp ../src/ui/TextSettingsDialog.h
    ../src/composition/TextStyle.cpp ../src/render/TextRender.cpp
    ../src/composition/Composition.cpp ../src/composition/KeyFrame.cpp
    ../src/project/VegfxSerializer.cpp ../src/project/VegfxMerge.cpp ../src/project/EffectPresets.cpp ../src/media/MediaManager.cpp ../src/media/MediaAsset.cpp
    ../src/media/PsdDocument.cpp ../src/media/LayeredImage.cpp ../src/project/PsdImport.cpp
    ../src/media/VideoProbe.cpp ../src/media/Vlc4Adapter.cpp ../src/media/VlcBackend.cpp ../src/core/Log.cpp
    ../src/model3d/ModelLoader.cpp ../src/model3d/ModelImportSettings.cpp
    ../src/model3d/AlembicReader.cpp ../src/model3d/FbxReader.cpp ../src/model3d/GltfReader.cpp ../src/model3d/LwoReader.cpp ../src/model3d/ThreeDsReader.cpp
    ../src/model3d/Mesh.cpp)
target_include_directories(textpanel_regression PRIVATE ../src)
target_link_libraries(textpanel_regression PRIVATE Qt6::Widgets Qt6::Test Qt6::Svg Qt6::Xml ${OPENVEGAS_ZLIB})
set_target_properties(textpanel_regression PROPERTIES AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/../ui/panels")
enable_testing()
add_test(NAME textpanel_regression COMMAND textpanel_regression)
set_tests_properties(textpanel_regression PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

get_target_property(TIMELINE_TEST_SOURCES textpanel_regression SOURCES)
list(REMOVE_ITEM TIMELINE_TEST_SOURCES textpanel_regression.cpp)
add_executable(timeline_regression timeline_regression.cpp ${TIMELINE_TEST_SOURCES}
    ../ui/panels/AudioMeters.ui
    ../ui/panels/Controls.ui
    ../ui/panels/History.ui
    ../ui/panels/Layer.ui
    ../ui/panels/Layout.ui
    ../ui/panels/Library.ui
    ../ui/panels/Media.ui
    ../ui/panels/Preview360.ui
    ../ui/panels/Start.ui
    ../ui/panels/Timeline.ui
    ../ui/panels/Track.ui
    ../ui/panels/Trimmer.ui
    ../src/ui/TimelineWidget.cpp ../src/ui/TimelineEditing.cpp ../src/ui/TimelineTreeRows.cpp
    ../src/ui/TimelineValueGraphView.cpp ../src/ui/EffectInspector.cpp ../src/plugin/EffectRender.cpp
    ../src/plugin/NativeEffectRender.cpp ../src/plugin/NativeEffectRender.h
    ../src/plugin/NativePlugin.cpp ../src/plugin/NativePlugin.h
    ../src/plugin/PluginManager.cpp ../src/plugin/PluginManager.h
    ../src/plugin/OfxHost.cpp ../src/plugin/OfxHost.h
    ../src/ui/LayerPanel.cpp ../src/ui/TrackPanel.cpp
    ../src/ui/Preview360VideoPanel.cpp
    ../src/ui/TrimmerPanel.cpp ../src/ui/TrimmerPanel.h
    ../src/ui/HistoryPanel.cpp ../src/ui/HistoryPanel.h
    ../src/ui/EffectsFavorites.cpp ../src/ui/EffectsFavorites.h
    ../src/ui/EffectsPanel.cpp ../src/ui/EffectsPanel.h ../ui/panels/Effects.ui
    ../src/ui/StartPanel.cpp ../src/ui/StartPanel.h
    ../src/ui/LibraryPanel.cpp ../src/ui/LibraryPanel.h
    ../src/ui/MediaPanel.cpp ../src/ui/MediaPanel.h
    ../src/ui/AudioMetersPanel.cpp ../src/ui/AudioMetersPanel.h
    ../src/ui/ViewerWidget.cpp ../src/ui/ViewerWidget.h ../src/ui/ViewerOverlay.h
    ../src/ui/Viewer360View.cpp ../src/ui/Viewer360View.h
    ../src/ui/TextTransformOverlay.cpp ../src/ui/TextTransformOverlay.h
    ../src/ui/ModelNodeOverlay.cpp ../src/ui/ModelNodeOverlay.h
    ../src/ui/SceneObjectOverlay.cpp ../src/ui/SceneObjectOverlay.h
    ../src/ui/NativeCustomUiOverlay.cpp ../src/ui/NativeCustomUiOverlay.h
    ../src/ui/NativeInstanceHost.cpp ../src/ui/NativeInstanceHost.h
    ../src/ui/MediaSettingsDialog.cpp ../src/ui/MediaSettingsDialog.h
    ../src/ui/ModelAnimationDialog.cpp ../src/ui/ModelAnimationDialog.h
    ../src/ui/Model3DSettingsDialog.cpp ../src/ui/Model3DSettingsDialog.h
    ../src/ui/ViewScaleButton.cpp ../src/ui/ViewScaleButton.h
    ../src/ui/ViewerTransportBar.cpp ../src/ui/ViewerTransportBar.h
    ../src/ui/DockTitleBar.cpp ../src/ui/DockTitleBar.h
    ../src/ui/LayoutPanel.cpp ../src/ui/LayoutPanel.h
    ../src/ui/ScrubberSpinBox.cpp ../src/ui/ScrubberSpinBox.h
    ../src/app/Settings.cpp ../src/app/Settings.h
    ../src/app/FileAssociation.cpp ../src/app/FileAssociation.h
    ../src/render/RenderManager.cpp ../src/render/AudioExport.cpp ../src/model3d/Renderer3D.cpp
    ../src/render/PreRenderManager.cpp ../src/render/PreRenderManager.h
    ../src/render/NestedAudioMix.cpp ../src/render/NestedAudioMix.h
    ../src/render/TextGeometry.cpp ../src/render/TextGeometry.h
    ../src/render/LayerGeometry.cpp ../src/render/LayerGeometry.h
    ../src/render/FrameDiskCache.cpp ../src/render/FrameDiskCache.h
    ../src/render/VideoEncoder.cpp ../src/render/VideoEncoder.h
    ../src/media/AudioWaveform.cpp ../src/media/AudioWaveform.h
    ../src/media/ConformedAudio.cpp ../src/media/ConformedAudio.h
    ../src/media/DecodedFrameCache.cpp ../src/media/DecodedFrameCache.h
    ../src/media/PreviewDecoder.cpp ../src/media/PreviewDecoder.h
    ../src/media/ProxyMedia.cpp ../src/media/ProxyMedia.h
    ../src/ui/PromptMessage.cpp ../src/ui/PromptMessage.h
    ../src/ui/CameraRule.cpp ../src/ui/CameraRule.h
    ../src/ui/AutoSave.cpp ../src/ui/AutoSave.h
    ../src/ui/LearnSidebar.cpp ../src/ui/LearnSidebar.h
    ../src/ui/ProjectSettingsDialog.cpp ../src/ui/ProjectSettingsDialog.h
    ../src/ui/RecoveredProjectsDialog.cpp ../src/ui/RecoveredProjectsDialog.h
    ../src/ui/ImportCompositionDialog.cpp ../src/ui/ImportCompositionDialog.h
    ../src/ui/CompositionSettingsDialog.cpp ../src/ui/CompositionSettingsDialog.h
    ../src/app/AVTemplates.cpp ../src/app/AVTemplates.h
    ../src/render/ExportJob.cpp ../src/render/ExportJob.h ../src/media/ExrImage.cpp ../src/media/ExrImage.h
    ../src/render/ExportPreset.cpp ../src/render/ExportPreset.h
    ../src/ui/ExportPresets.cpp ../src/ui/ExportPresets.h
    ../src/cache/CacheDB.cpp ../src/cache/CacheDB.h
    ../src/ui/ExportQueue.cpp ../src/ui/ExportQueue.h ../src/ui/ExportQueueView.cpp ../src/ui/ExportQueueView.h
    ../src/composition/MotionTracker.cpp ../src/composition/MotionTracker.h)
target_include_directories(timeline_regression PRIVATE ../src)
target_link_libraries(timeline_regression PRIVATE Qt6::Widgets Qt6::Test Qt6::Svg Qt6::Xml Qt6::OpenGL Qt6::Sql ${OPENVEGAS_ZLIB})
include(../cmake/Vulkan.cmake)
openvegas_enable_vulkan(timeline_regression)
set_target_properties(timeline_regression PROPERTIES AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/../ui/panels")
target_compile_definitions(timeline_regression PRIVATE
    OPENVEGAS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")
if(WIN32)
    target_compile_definitions(timeline_regression PRIVATE NOMINMAX UNICODE _UNICODE)
endif()
# Force the text logger onto stdout on Windows. Without an explicit logger,
# QtTest can return a failure to CTest while writing no captured diagnostics.
# The standard output does not reach CTest's log; the file says which
# function failed.
add_test(NAME timeline_regression COMMAND timeline_regression -o -,txt -o ${CMAKE_CURRENT_BINARY_DIR}/timeline_ctest.txt,txt)
set_tests_properties(timeline_regression PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(options_regression options_regression.cpp
    ../src/ui/OptionsDialog.cpp ../src/ui/OptionsDialog.h ../ui/OptionsDialog.ui
    ../src/ui/Theme.cpp ../src/app/Settings.cpp ../src/app/Translations.cpp
    ../src/app/PluginFolders.cpp ../src/app/PluginFolders.h
    ../src/ui/PromptMessage.cpp ../src/ui/PromptMessage.h
    ../src/ui/AutoSave.cpp ../src/ui/AutoSave.h
    ../src/app/AVTemplates.cpp ../src/app/AVTemplates.h
    ../src/app/GpuDriver.cpp ../src/app/GpuDriver.h
    ../src/plugin/OfxHost.cpp ../src/plugin/OfxHost.h)
target_include_directories(options_regression PRIVATE ../src)
target_link_libraries(options_regression PRIVATE Qt6::Widgets Qt6::Test Qt6::Xml)
if(TARGET ov_vulkan)
    target_compile_definitions(options_regression PRIVATE OPENVEGAS_WITH_VULKAN)
endif()
set_target_properties(options_regression PROPERTIES AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/../ui")
add_test(NAME options_regression COMMAND options_regression)
set_tests_properties(options_regression PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(ui_stubs_regression ui_stubs_regression.cpp
    ../src/ui/VoiceoverDialog.cpp ../src/ui/VoiceoverDialog.h ../src/ui/Theme.cpp
    ../src/ui/ExportPanel.cpp ../src/ui/ExportPanel.h ../ui/ExportPanel.ui ../src/app/Settings.cpp
    ../src/ui/ExportPresets.cpp ../src/ui/ExportPresets.h ../src/render/ExportPreset.cpp
    ../src/render/ExportPreset.h ../src/render/VideoEncoder.cpp ../src/render/VideoEncoder.h
    ../src/core/Log.cpp ../src/core/Log.h)
target_include_directories(ui_stubs_regression PRIVATE ../src)
target_link_libraries(ui_stubs_regression PRIVATE Qt6::Widgets Qt6::Test Qt6::Xml)
set_target_properties(ui_stubs_regression PROPERTIES AUTOUIC ON
    AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/../ui")
add_test(NAME ui_stubs_regression COMMAND ui_stubs_regression -o -,txt)
set_tests_properties(ui_stubs_regression PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(audio_regression audio_regression.cpp
    ../src/media/AudioPlayer.cpp ../src/media/AudioPlayer.h ../src/media/Vlc4Adapter.cpp ../src/media/VlcBackend.cpp ../src/core/Log.cpp
    ../src/plugin/NativeEffectRender.cpp ../src/plugin/NativePlugin.cpp
    ../src/composition/Composition.cpp ../src/composition/KeyFrame.cpp)
target_include_directories(audio_regression PRIVATE ../src)
target_link_libraries(audio_regression PRIVATE Qt6::Test Qt6::Gui Qt6::OpenGL)
if(WIN32)
    target_compile_definitions(audio_regression PRIVATE NOMINMAX UNICODE _UNICODE)
endif()
add_test(NAME audio_regression COMMAND audio_regression -o -,txt)

find_package(Qt6 6.8 REQUIRED COMPONENTS LinguistTools)
set(TRANSLATION_TEST_QMS)
foreach(locale ru ja zh_CN)
    set(qm "${CMAKE_CURRENT_BINARY_DIR}/translation-catalogs/${locale}/openvegaseffects_${locale}.qm")
    add_custom_command(OUTPUT "${qm}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/translation-catalogs/${locale}"
        COMMAND Qt6::lrelease "${CMAKE_CURRENT_SOURCE_DIR}/../translations/openvegaseffects_${locale}.ts" -qm "${qm}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../translations/openvegaseffects_${locale}.ts"
        VERBATIM)
    list(APPEND TRANSLATION_TEST_QMS "${qm}")
    set(plugin_qm "${CMAKE_CURRENT_BINARY_DIR}/translation-catalogs/${locale}/openvegaseffects_plugins_${locale}.qm")
    add_custom_command(OUTPUT "${plugin_qm}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/translation-catalogs/${locale}"
        COMMAND Qt6::lrelease "${CMAKE_CURRENT_SOURCE_DIR}/../translations/openvegaseffects_plugins_${locale}.ts" -qm "${plugin_qm}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../translations/openvegaseffects_plugins_${locale}.ts"
        VERBATIM)
    list(APPEND TRANSLATION_TEST_QMS "${plugin_qm}")
endforeach()
target_sources(options_regression PRIVATE ${TRANSLATION_TEST_QMS})
target_sources(timeline_regression PRIVATE ${TRANSLATION_TEST_QMS})
target_compile_definitions(timeline_regression PRIVATE
    TRANSLATION_TEST_ROOT="${CMAKE_CURRENT_BINARY_DIR}/translation-catalogs")
target_compile_definitions(options_regression PRIVATE
    TRANSLATION_TEST_ROOT="${CMAKE_CURRENT_BINARY_DIR}/translation-catalogs")
if(MSVC)
    target_compile_options(options_regression PRIVATE /utf-8)
    target_compile_options(timeline_regression PRIVATE /utf-8 /bigobj)
endif()
add_executable(translation_regression translation_regression.cpp
    ../src/app/Translations.cpp ${TRANSLATION_TEST_QMS})
target_include_directories(translation_regression PRIVATE ../src)
target_link_libraries(translation_regression PRIVATE Qt6::Core Qt6::Test)
target_compile_definitions(translation_regression PRIVATE
    TRANSLATION_TEST_ROOT="${CMAKE_CURRENT_BINARY_DIR}/translation-catalogs")
if(MSVC)
    target_compile_options(translation_regression PRIVATE /utf-8)
endif()
add_test(NAME translation_regression COMMAND translation_regression -o -,txt)

foreach(audio_target options_regression ui_stubs_regression)
    target_sources(${audio_target} PRIVATE ../src/media/AudioCapture.cpp ../src/media/Vlc4Adapter.cpp ../src/media/VlcBackend.cpp ../src/core/Log.cpp)
    if(WIN32)
        target_compile_definitions(${audio_target} PRIVATE NOMINMAX UNICODE _UNICODE)
        target_link_libraries(${audio_target} PRIVATE ole32 oleaut32 strmiids)
    elseif(APPLE)
        target_link_libraries(${audio_target} PRIVATE "-framework CoreAudio" "-framework CoreFoundation")
    endif()
endforeach()

include_directories(../thirdparty/vlc/include)
include_directories(../thirdparty/openfx/include)

# OpenFX plug-ins for the OpenFX host's tests, laid out as an installed bundle
# would be (<name>.ofx.bundle/Contents/<arch>/<name>.ofx), and the sandbox
# that describes a binary out of process.
if(WIN32)
    set(OFX_TEST_ARCH Win64)
elseif(APPLE)
    set(OFX_TEST_ARCH MacOS)
else()
    set(OFX_TEST_ARCH Linux-x86-64)
endif()
set(OFX_TEST_ROOT "${CMAKE_CURRENT_BINARY_DIR}/ofx-plugins")
foreach(ofx_name OpenVegasTest OpenVegasCrash)
    add_library(${ofx_name} MODULE ofx/TestOfxPlugins.cpp)
    set_target_properties(${ofx_name} PROPERTIES PREFIX "" SUFFIX ".ofx")
    add_custom_command(TARGET ${ofx_name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${OFX_TEST_ROOT}/${ofx_name}.ofx.bundle/Contents/${OFX_TEST_ARCH}"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:${ofx_name}>"
            "${OFX_TEST_ROOT}/${ofx_name}.ofx.bundle/Contents/${OFX_TEST_ARCH}/${ofx_name}.ofx"
        VERBATIM)
    add_dependencies(timeline_regression ${ofx_name})
endforeach()
target_compile_definitions(OpenVegasCrash PRIVATE OPENVEGAS_OFX_CRASH)
add_executable(ofx_describe_sandbox ofx/OfxDescribeSandbox.cpp ../src/plugin/OfxHost.cpp ../src/core/Log.cpp)
target_include_directories(ofx_describe_sandbox PRIVATE ../src)
target_link_libraries(ofx_describe_sandbox PRIVATE Qt6::Gui)
add_dependencies(timeline_regression ofx_describe_sandbox)
target_compile_definitions(timeline_regression PRIVATE
    OFX_TEST_ROOT="${OFX_TEST_ROOT}"
    OFX_SANDBOX_EXECUTABLE="$<TARGET_FILE:ofx_describe_sandbox>")

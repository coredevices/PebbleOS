# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The XS JavaScript engine. Moddable's own makefiles build the host tools
# (xsc, xsid, xsl and the mcconfig bundle), then mcconfig generates
# mc.xs.c and mc.resources.c from the Pebble host manifest. CMake supplies
# the host compiler and make and tracks the inputs; the artifacts stay
# under moddable/build, where the makefiles cache them. The generated
# sources then compile into the firmware like any other.

set(moddable ${CMAKE_CURRENT_SOURCE_DIR}/moddable)

find_program(PBL_HOST_CC NAMES cc clang gcc REQUIRED
  DOC "Host C compiler, for the Moddable tools")
find_program(PBL_MAKE NAMES gmake make REQUIRED
  DOC "GNU make, for the Moddable tools")
if(CMAKE_HOST_APPLE)
  set(host_os mac)
elseif(CMAKE_HOST_LINUX)
  set(host_os lin)
else()
  message(FATAL_ERROR "The Moddable host tools only build on macOS and Linux")
endif()
set(tools_bin ${moddable}/build/bin/${host_os}/release)

# Runs one Moddable build step through the shell, keeping its output in a
# log that is only shown when the step fails.
function(pbl_moddable_step var name)
  set(log ${CMAKE_CURRENT_BINARY_DIR}/${name}.log)
  string(JOIN " " command ${ARGN})
  set(${var} sh -c "${command} >${log} 2>&1 || ! cat ${log} >&2" PARENT_SCOPE)
endfunction()

set(make_vars GOAL=release CC=${PBL_HOST_CC} MODDABLE=${moddable} XS_DIR=${moddable}/xs
              BUILD_DIR=${moddable}/build)
set(xs_makefiles ${moddable}/xs/makefiles/${host_os})
pbl_moddable_step(make_xsc xsc ${PBL_MAKE} -f ${xs_makefiles}/xsc.mk ${make_vars})
pbl_moddable_step(make_xsid xsid ${PBL_MAKE} -f ${xs_makefiles}/xsid.mk ${make_vars})
pbl_moddable_step(make_xsl xsl ${PBL_MAKE} -f ${xs_makefiles}/xsl.mk ${make_vars})
pbl_moddable_step(make_tools tools
  ${PBL_MAKE} -C ${moddable}/build/makefiles/${host_os} -f tools.mk ${make_vars})

set(host_tools ${tools_bin}/xsc ${tools_bin}/xsid ${tools_bin}/xsl ${tools_bin}/tools
               ${tools_bin}/mcconfig ${tools_bin}/mcrez)
file(GLOB_RECURSE host_tool_sources CONFIGURE_DEPENDS
  ${moddable}/xs/*.c ${moddable}/xs/*.h ${xs_makefiles}/*.mk
  ${moddable}/tools/*.js ${moddable}/tools/*.c ${moddable}/tools/*.h
  ${moddable}/build/makefiles/${host_os}/tools.mk
)
add_custom_command(
  OUTPUT ${host_tools}
  COMMAND ${make_xsc}
  COMMAND ${make_xsid}
  COMMAND ${make_xsl}
  COMMAND ${make_tools}
  DEPENDS ${host_tool_sources}
  COMMENT "Building the Moddable host tools"
  VERBATIM
)

set(host_manifest ${moddable}/build/devices/pebble/host/manifest.json)
set(moddable_host_dir ${moddable}/build/tmp/pebble/release/host)
# The generated headers land here, so the directory has to be on the
# include path before the step that fills it has run.
file(MAKE_DIRECTORY ${moddable_host_dir})
file(GLOB_RECURSE host_sources CONFIGURE_DEPENDS
  ${moddable}/modules/* ${moddable}/build/devices/pebble/* ${moddable}/typings/*
  ${moddable}/examples/*.js ${moddable}/examples/*.json
)
set(moddable_generated
  ${moddable_host_dir}/mc.xs.c
  ${moddable_host_dir}/mc.resources.c
  ${moddable_host_dir}/mc.defines.h
  ${moddable_host_dir}/mc.format.h
  ${moddable_host_dir}/mc.rotation.h
  ${moddable_host_dir}/mc.xs.h
)
# mcconfig generates the makefile for the host app and runs it; the tools
# it calls by name come from the bin directory built above.
# Nix's STRINGS tool variable conflicts with Moddable's resource list.
pbl_moddable_step(mcconfig host
  STRINGS= PATH=${tools_bin}:$PATH MODDABLE=${moddable} ${tools_bin}/mcconfig -m -p pebble ${host_manifest})
add_custom_command(
  OUTPUT ${moddable_generated}
  COMMAND ${mcconfig}
  DEPENDS ${host_tools} ${host_manifest} ${host_sources} ${moddable}/tools/mcconfig/make.pebble.mk
  COMMENT "Generating the Moddable host sources"
  VERBATIM
)

# xsHost.h includes mc.defines.h, so every library that reaches the engine's
# headers has to wait for the generator, not just the ones built from its
# generated sources.
add_custom_target(pbl_moddable_host DEPENDS ${moddable_generated})
add_dependencies(pbl_generated_headers pbl_moddable_host)

set(sources
  moddable/xs/platforms/mc/xsHosts.c
  moddable/xs/platforms/pebble/xsHost.c
  moddable/xs/platforms/pebble/xsPlatform.c
  moddable/xs/sources/xsAPI.c
  moddable/xs/sources/xsAll.c
  moddable/xs/sources/xsArguments.c
  moddable/xs/sources/xsArray.c
  moddable/xs/sources/xsAtomics.c
  moddable/xs/sources/xsBigInt.c
  moddable/xs/sources/xsBoolean.c
  moddable/xs/sources/xsCode.c
  moddable/xs/sources/xsCommon.c
  moddable/xs/sources/xsDataView.c
  moddable/xs/sources/xsDate.c
  moddable/xs/sources/xsDebug.c
  moddable/xs/sources/xsError.c
  moddable/xs/sources/xsFunction.c
  moddable/xs/sources/xsGenerator.c
  moddable/xs/sources/xsGlobal.c
  moddable/xs/sources/xsJSON.c
  moddable/xs/sources/xsLexical.c
  moddable/xs/sources/xsLockdown.c
  moddable/xs/sources/xsMapSet.c
  moddable/xs/sources/xsMarshall.c
  moddable/xs/sources/xsMath.c
  moddable/xs/sources/xsMemory.c
  moddable/xs/sources/xsModule.c
  moddable/xs/sources/xsNumber.c
  moddable/xs/sources/xsObject.c
  moddable/xs/sources/xsPlatforms.c
  moddable/xs/sources/xsProfile.c
  moddable/xs/sources/xsPromise.c
  moddable/xs/sources/xsProperty.c
  moddable/xs/sources/xsProxy.c
  moddable/xs/sources/xsRegExp.c
  moddable/xs/sources/xsRun.c
  moddable/xs/sources/xsScope.c
  moddable/xs/sources/xsScript.c
  moddable/xs/sources/xsSnapshot.c
  moddable/xs/sources/xsSourceMap.c
  moddable/xs/sources/xsString.c
  moddable/xs/sources/xsSymbol.c
  moddable/xs/sources/xsSyntaxical.c
  moddable/xs/sources/xsTree.c
  moddable/xs/sources/xsType.c
  moddable/xs/sources/xsdtoa.c
  moddable/xs/sources/xsmc.c
  moddable/xs/sources/xsre.c
  moddable/xs/tools/fdlibm/e_acos.c
  moddable/xs/tools/fdlibm/e_acosh.c
  moddable/xs/tools/fdlibm/e_asin.c
  moddable/xs/tools/fdlibm/e_atan2.c
  moddable/xs/tools/fdlibm/e_atanh.c
  moddable/xs/tools/fdlibm/e_cosh.c
  moddable/xs/tools/fdlibm/e_exp.c
  moddable/xs/tools/fdlibm/e_fmod.c
  moddable/xs/tools/fdlibm/e_hypot.c
  moddable/xs/tools/fdlibm/e_log.c
  moddable/xs/tools/fdlibm/e_log10.c
  moddable/xs/tools/fdlibm/e_pow.c
  moddable/xs/tools/fdlibm/e_rem_pio2.c
  moddable/xs/tools/fdlibm/e_sinh.c
  moddable/xs/tools/fdlibm/k_cos.c
  moddable/xs/tools/fdlibm/k_exp.c
  moddable/xs/tools/fdlibm/k_rem_pio2.c
  moddable/xs/tools/fdlibm/k_sin.c
  moddable/xs/tools/fdlibm/k_tan.c
  moddable/xs/tools/fdlibm/s_asinh.c
  moddable/xs/tools/fdlibm/s_atan.c
  moddable/xs/tools/fdlibm/s_cbrt.c
  moddable/xs/tools/fdlibm/s_ceil.c
  moddable/xs/tools/fdlibm/s_cos.c
  moddable/xs/tools/fdlibm/s_expm1.c
  moddable/xs/tools/fdlibm/s_log1p.c
  moddable/xs/tools/fdlibm/s_scalbn.c
  moddable/xs/tools/fdlibm/s_sin.c
  moddable/xs/tools/fdlibm/s_tan.c
  moddable/xs/tools/fdlibm/s_tanh.c
  moddable/xs/tools/fdlibm/s_trunc.c
  moddable/modules/embedded/common/builtinCommon.c
  moddable/modules/files/resource/Resource.c
  moddable/modules/base/easing/easing.c
  moddable/modules/base/debug/modDebug.c
  moddable/modules/base/instrumentation/modInstrumentation.c
  moddable/modules/base/time/pebble/modTime.c
  moddable/modules/base/timer/modTimer.c
  moddable/modules/base/timer/pebble/timer.c
  moddable/modules/embedded/storage/key-value/pebble/storage-pebble.c
  moddable/modules/commodetto/commodettoParseBMF.c
  moddable/modules/commodetto/commodettoParseBMP.c
  moddable/modules/commodetto/commodettoParseRLE.c
  moddable/modules/commodetto/commodettoBitmap.c
  moddable/modules/commodetto/commodettoPocoCore.c
  moddable/build/devices/pebble/modules/pocoblit/commodettoPocoBlit-pebble.c
  moddable/modules/commodetto/cfeBMF.c
  moddable/modules/data/qrcode/qrcode.c
  moddable/modules/data/url/url.c
  moddable/modules/piu/All/piuApplication.c
  moddable/modules/piu/All/piuBehavior.c
  moddable/modules/piu/All/piuColor.c
  moddable/modules/piu/All/piuColumn.c
  moddable/modules/piu/All/piuContent.c
  moddable/modules/piu/All/piuContainer.c
  moddable/modules/piu/All/piuLabel.c
  moddable/modules/piu/All/piuLayout.c
  moddable/modules/piu/All/piuLocals.c
  moddable/modules/piu/All/piuPort.c
  moddable/modules/piu/All/piuRectangle.c
  moddable/modules/piu/All/piuRow.c
  moddable/modules/piu/All/piuScroller.c
  moddable/modules/piu/All/piuSkin.c
  moddable/modules/piu/All/piuStyle.c
  moddable/modules/piu/All/piuText.c
  moddable/modules/piu/All/piuTimeline.c
  moddable/modules/piu/All/piuTransition.c
  moddable/modules/piu/Pebble/piuFont.c
  moddable/modules/piu/Pebble/piuInverter.c
  moddable/modules/piu/Pebble/piuQRCode.c
  moddable/modules/piu/Pebble/piuRoundRect.c
  moddable/modules/piu/Pebble/piuScreenBuffer.c
  moddable/modules/piu/Pebble/piuSVGImage.c
  moddable/modules/piu/Pebble/piuTexture.c
  moddable/modules/piu/Pebble/piuView.c
  moddable/build/devices/pebble/modules/display/pebble-display.c
  moddable/build/devices/pebble/modules/poco/poco-pebble.c
  moddable/build/devices/pebble/modules/button/pebblebutton.c
  moddable/build/devices/pebble/modules/global/pebble-global.c
  moddable/build/devices/pebble/modules/message/pebble-appmessage.c
  moddable/build/devices/pebble/modules/accelerometer/pebble-accelerometer.c
  moddable/build/devices/pebble/modules/battery/pebble-battery.c
  moddable/build/devices/pebble/modules/compass/pebble-compass.c
  moddable/build/devices/pebble/modules/touch/pebble-touch.c
  moddable/build/devices/pebble/modules/vibes/vibes.c
  moddable/build/devices/pebble/modules/wakeup/wakeup.c
  moddable/build/devices/pebble/modules/dictation/dictation.c
  moddable/build/devices/pebble/modules/health/pebble-health.c
  moddable/modules/embedded/storage/files/pebble/files-pebble.c
  moddable/modules/embedded/io/audio/in/pebble/audioin.c
  moddable/modules/embedded/io/audio/out/pebble/audioout.c
  ${moddable_host_dir}/mc.xs.c
  ${moddable_host_dir}/mc.resources.c
  moddable/build/devices/pebble/modules/archive-resource/Archive.c
  moddable/build/devices/pebble/modules/archive-resource/ArchivePebbleResource.c
  moddable/build/devices/pebble/host/main-appinfo.c
  moddable/xs/sources/xsffi.c
  moddable/modules/base/ffi/pebble/ffi.c
)

set(includes
  moddable/xs/includes
  moddable/xs/sources
  moddable/xs/platforms/mc
  moddable/xs/platforms/pebble
  moddable/xs/tools/fdlibm
  moddable/modules/base/timer
  moddable/modules/base/instrumentation
  moddable/modules/commodetto/gif
  moddable/modules/commodetto
  moddable/modules/embedded/common
  moddable/modules/embedded/display
  moddable/modules/piu/All
  moddable/modules/piu/MC
  ${moddable_host_dir}
)

pbl_include_directories(${includes})

pbl_library_named(libxs)
pbl_library_kind(stlib)
pbl_library_sources(${sources})
if(CONFIG_MODDABLE_XIP)
  pbl_linker_sources(memory xip-memory.ld)
  pbl_linker_sources(rom-start xip-sections.ld)
endif()
if((CONFIG_SOC_NRF52840 OR PBL_FORCE_XIP_ERRATA216) AND CONFIG_MODDABLE_XIP)
  pbl_library_sources(xip_veneers.S)
  set(_e216_script "${PBL_BASE}/tools/cmake/nrf52_xip_errata216.py")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_e216_script}")
  file(SHA256 "${_e216_script}" _e216_sha256)
  string(SUBSTRING "${_e216_sha256}" 0 12 _e216_short)
  execute_process(
    COMMAND ${CMAKE_C_COMPILER} -print-prog-name=as
    OUTPUT_VARIABLE _pbl_real_as
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
  )
  set(_e216_dir "${CMAKE_CURRENT_BINARY_DIR}/errata216_as_${_e216_short}")
  set(_e216_as "${_e216_dir}/as")
  file(MAKE_DIRECTORY "${_e216_dir}")
  file(WRITE "${_e216_as}"
    "#!/bin/sh\nexec \"${PYTHON_EXECUTABLE}\" \"${_e216_script}\" --as \"${_pbl_real_as}\" \"$@\"\n"
  )
  file(CHMOD "${_e216_as}"
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
                GROUP_READ GROUP_EXECUTE
                WORLD_READ WORLD_EXECUTE
  )
  set(_e216_sources ${sources})
  # xsPlatform.c stays in internal FLASH (see xip-sections.ld), so it cannot hit
  # QSPI XIP Erratum [216] and must not call veneers placed in .alloy.
  list(REMOVE_ITEM _e216_sources moddable/xs/platforms/pebble/xsPlatform.c)
  set_source_files_properties(${_e216_sources} PROPERTIES
    COMPILE_OPTIONS "-B${_e216_dir};-mpure-code;-mlong-calls;-fno-jump-tables"
  )
endif()
pbl_library_compile_options(
  -Os
  -Dpebble
  -DmxUseDefaultSharedChunks=1
  -DkCommodettoBitmapFormat=kCommodettoBitmapMonochromeAligned
  -DkPocoRotation=0
  -DkPocoFrameBuffer=1
  -DMODGCC=1
  -DMODINSTRUMENTATION=1
  -DmxInstrument
  -DmxDebug
  -fno-strict-aliasing
  -fomit-frame-pointer
  -fshort-enums
  -mlittle-endian
  -mthumb-interwork
  -mtp=soft
  -munaligned-access
  -Wno-clobbered
  -Wno-sign-compare
  -Wno-strict-aliasing
  -Wno-unused-function
  -Wno-unused-variable
  -Wno-misleading-indentation
)

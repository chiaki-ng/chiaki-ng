# Translations, one chiaki-ng_<language>.ts each, such as chiaki-ng_de.ts or chiaki-ng_pt_BR.ts.
#   New language:  cmake -DCHIAKI_NEW_LANGUAGE=de <build folder>, then build the target update-translations
#   New texts:     build update-translations, which adds them to every file
#   Fill in:       Qt Linguist opens the .ts files
# Every file here is built into the app. Without Qt's linguist tools the app is built in English only.
find_package(Qt6 QUIET COMPONENTS LinguistTools)

file(GLOB ts_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/chiaki-ng_*.ts")

if(Qt6LinguistTools_FOUND)
	set(CHIAKI_NEW_LANGUAGE "" CACHE STRING "Language that update-translations starts a file for, such as de")
	set(update_files ${ts_files})
	if(CHIAKI_NEW_LANGUAGE)
		list(APPEND update_files "${CMAKE_CURRENT_SOURCE_DIR}/chiaki-ng_${CHIAKI_NEW_LANGUAGE}.ts")
		list(REMOVE_DUPLICATES update_files)
	endif()
	if(update_files)
		add_custom_target(update-translations
			COMMAND Qt6::lupdate -no-obsolete -locations none -extensions cpp,h,qml "${PROJECT_SOURCE_DIR}/gui/src" "${PROJECT_SOURCE_DIR}/gui/include" -ts ${update_files}
			VERBATIM)
	endif()
	if(ts_files)
		qt6_add_lrelease(TS_FILES ${ts_files} QM_FILES_OUTPUT_VARIABLE qm_files)
		qt6_add_resources(chiaki chiaki_translations PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${qm_files})
	endif()
elseif(ts_files)
	message(WARNING "Qt's linguist tools are missing: the app is built in English only")
endif()

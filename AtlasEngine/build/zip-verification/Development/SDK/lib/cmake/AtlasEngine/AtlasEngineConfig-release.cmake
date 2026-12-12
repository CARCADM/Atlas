#----------------------------------------------------------------
# Generated CMake target import file for configuration "Release".
#----------------------------------------------------------------

# Commands may need to know the format version.
set(CMAKE_IMPORT_FILE_VERSION 1)

# Import target "Atlas::AtlasEngine" for configuration "Release"
set_property(TARGET Atlas::AtlasEngine APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(Atlas::AtlasEngine PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/AtlasEngine.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/AtlasEngine.dll"
  )

list(APPEND _cmake_import_check_targets Atlas::AtlasEngine )
list(APPEND _cmake_import_check_files_for_Atlas::AtlasEngine "${_IMPORT_PREFIX}/lib/AtlasEngine.lib" "${_IMPORT_PREFIX}/bin/AtlasEngine.dll" )

# Commands beyond this point should not need to know the version.
set(CMAKE_IMPORT_FILE_VERSION)

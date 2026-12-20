# Qt's bundled zlib is available with the standard Windows SDK. Other Qt
# builds may use the platform's zlib.
find_package(Qt6ZlibPrivate CONFIG QUIET)
if(TARGET Qt6::ZlibPrivate)
    set(OPENVEGAS_ZLIB Qt6::ZlibPrivate)
else()
    find_package(ZLIB REQUIRED)
    set(OPENVEGAS_ZLIB ZLIB::ZLIB)
endif()

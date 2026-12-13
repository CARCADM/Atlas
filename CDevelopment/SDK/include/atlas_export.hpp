#pragma once

#if defined(_WIN32)
#    if defined(ATLAS_ENGINE_BUILD)
#        define ATLAS_API __declspec(dllexport)
#    else
#        define ATLAS_API __declspec(dllimport)
#    endif
#elif defined(__GNUC__)
#    define ATLAS_API __attribute__((visibility("default")))
#else
#    define ATLAS_API
#endif

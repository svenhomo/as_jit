#pragma once

#if defined(_WIN32) && defined(ASJIT_SHARED)
#  if defined(ASJIT_EXPORTS)
#    define ASJIT_API __declspec(dllexport)
#  else
#    define ASJIT_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) && defined(ASJIT_SHARED)
#  define ASJIT_API __attribute__((visibility("default")))
#else
#  define ASJIT_API
#endif

#if defined(_WIN32) && !defined(__MINGW32__)
#error "ea-FRDT requires MinGW target (x86_64-w64-mingw32 / x86_64-w64-windows-gnu). Do not use MSVC or LLVM's default windows-msvc clang; use MSYS2 clang64."
#endif
/* c_api.h — C ABI for libeafrdt (pure C23).
 *
 * Link against libeafrdt.dll (import library liblibeafrdt.dll.a) or link the
 * exported CMake target eafrdt::eafrdt, which sets every flag for you.
 *
 * Windows DLL consumers must define EAFRDT_USE_DLL before including this header;
 * the DLL itself is built with EAFRDT_BUILD_DLL. Static-archive consumers need
 * neither macro.
 *
 * Threading: the walk engine keeps process-wide reporting state, so eafrdt_walk
 * serialises concurrent callers internally. It is safe to call from any thread,
 * but two walks never run in parallel inside one process.
 */
#ifndef EAFRDT_C_API_H
#define EAFRDT_C_API_H

#if defined(_WIN32)
#  if defined(EAFRDT_BUILD_DLL)
#    define EAFRDT_API __declspec(dllexport)
#  elif defined(EAFRDT_USE_DLL)
#    define EAFRDT_API __declspec(dllimport)
#  else
#    define EAFRDT_API
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define EAFRDT_API __attribute__((visibility("default")))
#else
#  define EAFRDT_API
#endif

/* Version of this header and of the library it describes. */
#define EAFRDT_VERSION_MAJOR 1
#define EAFRDT_VERSION_MINOR 0
#define EAFRDT_VERSION_PATCH 7
#define EAFRDT_VERSION_STRING "1.0.7"

#ifdef __cplusplus
extern "C" {
#endif

/* Format IDs */
enum eafrdt_fmt {
    EAFRDT_FP4 = 0,
    EAFRDT_FP6,
    EAFRDT_FP8_E4M3,
    EAFRDT_FP8_E5M2,
    EAFRDT_FP16,
    EAFRDT_BF16,
    EAFRDT_TF32,
    EAFRDT_F32,
    EAFRDT_F64,
    EAFRDT_X87,
    EAFRDT_Q128,
    EAFRDT_BID32,
    EAFRDT_BID64,
    EAFRDT_BID128,
    EAFRDT_DPD32,
    EAFRDT_DPD64,
    EAFRDT_DPD128,
    EAFRDT_FMT_COUNT
};

/* Exit reasons */
enum eafrdt_reason {
    EAFRDT_OVERFLOW = 0,
    EAFRDT_UNDERFLOW = 1,
    EAFRDT_TIMEOUT = 2,
    EAFRDT_IDENTITY = 3,      /* 16 consecutive steps left the value unchanged */
    EAFRDT_NOT_A_NUMBER = 4   /* NaN reached (native float formats only) */
};

/* Walk one format from `start` multiplying by `multiplier` until exit.
 * Returns step count (0 if `fmt` is out of range). Sets *reason to the exit
 * reason (may be NULL). timeout_sec <= 0 means unlimited. */
EAFRDT_API long long eafrdt_walk(enum eafrdt_fmt fmt,
                                 double start,
                                 double multiplier,
                                 double timeout_sec,
                                 int* reason);

/* Library version string, e.g. "1.0.7". */
EAFRDT_API const char* eafrdt_version(void);

/* Number of supported formats (matches EAFRDT_FMT_COUNT). */
EAFRDT_API int eafrdt_format_count(void);

/* Canonical CLI token of a format ("fp128", "dec128", ...), NULL if invalid.
 * The returned pointer has static storage duration. */
EAFRDT_API const char* eafrdt_format_token(enum eafrdt_fmt fmt);

/* Display name of a format ("FP128", "Dec128[BID]", ...), NULL if invalid. */
EAFRDT_API const char* eafrdt_format_name(enum eafrdt_fmt fmt);

/* Natural record width in bytes (4/8/16), 0 if invalid. */
EAFRDT_API int eafrdt_format_bytes(enum eafrdt_fmt fmt);

/* Resolve a token or alias ("fp8", "e4m3", "decimal128", ...) to a format id.
 * Returns -1 when the token is unknown. */
EAFRDT_API int eafrdt_format_by_token(const char* token);

#ifdef __cplusplus
}
#endif

#endif /* EAFRDT_C_API_H */

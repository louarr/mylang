/* Portable Win32 / POSIX memory-mapped files and virtual memory protection shim.
 * Included directly by src/runtime/mylang_rt.c. */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#endif

#ifdef _MSC_VER
static __declspec(thread) char g_mylang_mmap_err[256] = "";
#else
static _Thread_local char g_mylang_mmap_err[256] = "";
#endif

static void mylang_mmap_set_err(const char* msg) {
    if (!msg) {
        g_mylang_mmap_err[0] = '\0';
        return;
    }
    snprintf(g_mylang_mmap_err, sizeof(g_mylang_mmap_err), "%s", msg);
}

#ifdef _WIN32
static void mylang_mmap_set_win_err(const char* prefix) {
    DWORD code = GetLastError();
    snprintf(g_mylang_mmap_err, sizeof(g_mylang_mmap_err), "%s (win32 error %lu)",
             prefix ? prefix : "mmap error", (unsigned long)code);
}

static DWORD mylang_mmap_win_prot(int32_t prot) {
    int r = (prot & 1) != 0;
    int w = (prot & 2) != 0;
    int x = (prot & 4) != 0;
    if (x) {
        if (w) return PAGE_EXECUTE_READWRITE;
        if (r) return PAGE_EXECUTE_READ;
        return PAGE_EXECUTE;
    }
    if (w) return PAGE_READWRITE;
    if (r) return PAGE_READONLY;
    return PAGE_NOACCESS;
}

static wchar_t* mylang_mmap_utf8_to_wide(const char* s) {
    if (!s) return NULL;
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (need <= 0) return NULL;
    wchar_t* w = (wchar_t*)malloc((size_t)need * sizeof(wchar_t));
    if (!w) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, need) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}
#else
static void mylang_mmap_set_errno(const char* prefix) {
    snprintf(g_mylang_mmap_err, sizeof(g_mylang_mmap_err), "%s (errno %d: %s)",
             prefix ? prefix : "mmap error", errno, strerror(errno));
}

static int mylang_mmap_posix_prot(int32_t prot) {
    int p = PROT_NONE;
    if (prot & 1) p |= PROT_READ;
    if (prot & 2) p |= PROT_WRITE;
    if (prot & 4) p |= PROT_EXEC;
    return p;
}
#endif

typedef struct {
    void* view;
    int64_t size;
    int32_t writable;
    int32_t closed;
#ifdef _WIN32
    HANDLE hFile;
    HANDLE hMap;
#else
    int fd;
#endif
} MylangMmapHandle;

const char* mylang_mmap_last_error(void) {
    return g_mylang_mmap_err;
}

int64_t mylang_mmap_page_size(void) {
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (int64_t)si.dwPageSize;
#else
    long ps = sysconf(_SC_PAGESIZE);
    return ps > 0 ? (int64_t)ps : 4096;
#endif
}

/* mode: 0 = readonly, 1 = readwrite (shared), 2 = copy-on-write (private) */
void* mylang_mmap_open(const char* path, int32_t mode) {
    mylang_mmap_set_err("");
    if (!path || path[0] == '\0') {
        mylang_mmap_set_err("empty file path");
        return NULL;
    }
    MylangMmapHandle* h = (MylangMmapHandle*)calloc(1, sizeof(MylangMmapHandle));
    if (!h) {
        mylang_mmap_set_err("out of memory");
        return NULL;
    }
    int is_rw = (mode == 1);
    int is_cow = (mode == 2);
    h->writable = (is_rw || is_cow) ? 1 : 0;
    h->closed = 0;

#ifdef _WIN32
    h->hFile = INVALID_HANDLE_VALUE;
    h->hMap = NULL;
    wchar_t* wpath = mylang_mmap_utf8_to_wide(path);
    if (!wpath) {
        mylang_mmap_set_err("invalid UTF-8 path");
        free(h);
        return NULL;
    }
    DWORD access = is_rw ? (GENERIC_READ | GENERIC_WRITE) : GENERIC_READ;
    DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE;
    h->hFile = CreateFileW(wpath, access, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wpath);
    if (h->hFile == INVALID_HANDLE_VALUE) {
        mylang_mmap_set_win_err("CreateFileW failed");
        free(h);
        return NULL;
    }
    LARGE_INTEGER fsz;
    if (!GetFileSizeEx(h->hFile, &fsz)) {
        mylang_mmap_set_win_err("GetFileSizeEx failed");
        CloseHandle(h->hFile);
        free(h);
        return NULL;
    }
    h->size = (int64_t)fsz.QuadPart;
    if (h->size == 0) {
        h->view = NULL;
        return h;
    }
    DWORD flProtect = is_rw ? PAGE_READWRITE : (is_cow ? PAGE_WRITECOPY : PAGE_READONLY);
    h->hMap = CreateFileMappingW(h->hFile, NULL, flProtect, 0, 0, NULL);
    if (!h->hMap) {
        mylang_mmap_set_win_err("CreateFileMappingW failed");
        CloseHandle(h->hFile);
        free(h);
        return NULL;
    }
    DWORD mapAccess = is_rw ? FILE_MAP_ALL_ACCESS : (is_cow ? FILE_MAP_COPY : FILE_MAP_READ);
    h->view = MapViewOfFile(h->hMap, mapAccess, 0, 0, 0);
    if (!h->view) {
        mylang_mmap_set_win_err("MapViewOfFile failed");
        CloseHandle(h->hMap);
        CloseHandle(h->hFile);
        free(h);
        return NULL;
    }
    return h;
#else
    h->fd = open(path, is_rw ? O_RDWR : O_RDONLY);
    if (h->fd < 0) {
        mylang_mmap_set_errno("open failed");
        free(h);
        return NULL;
    }
    struct stat st;
    if (fstat(h->fd, &st) != 0) {
        mylang_mmap_set_errno("fstat failed");
        close(h->fd);
        free(h);
        return NULL;
    }
    h->size = (int64_t)st.st_size;
    if (h->size == 0) {
        h->view = NULL;
        return h;
    }
    int prot = PROT_READ | ((is_rw || is_cow) ? PROT_WRITE : 0);
    int flags = is_cow ? MAP_PRIVATE : MAP_SHARED;
    void* v = mmap(NULL, (size_t)h->size, prot, flags, h->fd, 0);
    if (v == MAP_FAILED) {
        mylang_mmap_set_errno("mmap failed");
        close(h->fd);
        free(h);
        return NULL;
    }
    h->view = v;
    return h;
#endif
}

void* mylang_mmap_create(const char* path, int64_t size) {
    mylang_mmap_set_err("");
    if (!path || path[0] == '\0' || size <= 0) {
        mylang_mmap_set_err("invalid path or non-positive size");
        return NULL;
    }
    MylangMmapHandle* h = (MylangMmapHandle*)calloc(1, sizeof(MylangMmapHandle));
    if (!h) {
        mylang_mmap_set_err("out of memory");
        return NULL;
    }
    h->writable = 1;
    h->size = size;

#ifdef _WIN32
    h->hFile = INVALID_HANDLE_VALUE;
    h->hMap = NULL;
    wchar_t* wpath = mylang_mmap_utf8_to_wide(path);
    if (!wpath) {
        mylang_mmap_set_err("invalid UTF-8 path");
        free(h);
        return NULL;
    }
    h->hFile = CreateFileW(wpath, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wpath);
    if (h->hFile == INVALID_HANDLE_VALUE) {
        mylang_mmap_set_win_err("CreateFileW failed");
        free(h);
        return NULL;
    }
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)size;
    if (!SetFilePointerEx(h->hFile, li, NULL, FILE_BEGIN) || !SetEndOfFile(h->hFile)) {
        mylang_mmap_set_win_err("SetEndOfFile failed");
        CloseHandle(h->hFile);
        free(h);
        return NULL;
    }
    h->hMap = CreateFileMappingW(h->hFile, NULL, PAGE_READWRITE, 0, 0, NULL);
    if (!h->hMap) {
        mylang_mmap_set_win_err("CreateFileMappingW failed");
        CloseHandle(h->hFile);
        free(h);
        return NULL;
    }
    h->view = MapViewOfFile(h->hMap, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (!h->view) {
        mylang_mmap_set_win_err("MapViewOfFile failed");
        CloseHandle(h->hMap);
        CloseHandle(h->hFile);
        free(h);
        return NULL;
    }
    return h;
#else
    h->fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (h->fd < 0) {
        mylang_mmap_set_errno("open failed");
        free(h);
        return NULL;
    }
    if (ftruncate(h->fd, (off_t)size) != 0) {
        mylang_mmap_set_errno("ftruncate failed");
        close(h->fd);
        free(h);
        return NULL;
    }
    void* v = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, h->fd, 0);
    if (v == MAP_FAILED) {
        mylang_mmap_set_errno("mmap failed");
        close(h->fd);
        free(h);
        return NULL;
    }
    h->view = v;
    return h;
#endif
}

void* mylang_mmap_data(void* raw) {
    if (!raw || ((MylangMmapHandle*)raw)->closed) return NULL;
    return ((MylangMmapHandle*)raw)->view;
}

int64_t mylang_mmap_size(void* raw) {
    if (!raw || ((MylangMmapHandle*)raw)->closed) return 0;
    return ((MylangMmapHandle*)raw)->size;
}

int32_t mylang_mmap_is_writable(void* raw) {
    if (!raw || ((MylangMmapHandle*)raw)->closed) return 0;
    return ((MylangMmapHandle*)raw)->writable;
}

int32_t mylang_mmap_is_open(void* raw) {
    if (!raw) return 0;
    return ((MylangMmapHandle*)raw)->closed ? 0 : 1;
}

int32_t mylang_mmap_flush(void* raw, int64_t offset, int64_t length) {
    mylang_mmap_set_err("");
    if (!raw || ((MylangMmapHandle*)raw)->closed) {
        mylang_mmap_set_err("mmap handle is closed");
        return 0;
    }
    MylangMmapHandle* h = (MylangMmapHandle*)raw;
    if (!h->view || h->size == 0) return 1;
    if (offset < 0 || length < 0 || offset > h->size) {
        mylang_mmap_set_err("flush range out of bounds");
        return 0;
    }
    int64_t len = (length == 0) ? (h->size - offset) : length;
    if (len > h->size - offset) {
        mylang_mmap_set_err("flush length exceeds mapping");
        return 0;
    }
    char* p = (char*)h->view + offset;
#ifdef _WIN32
    if (!FlushViewOfFile(p, (SIZE_T)len)) {
        mylang_mmap_set_win_err("FlushViewOfFile failed");
        return 0;
    }
    if (h->writable && h->hFile != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(h->hFile);
    }
    return 1;
#else
    uintptr_t ps = (uintptr_t)mylang_mmap_page_size();
    uintptr_t addr = (uintptr_t)p;
    uintptr_t aligned = addr & ~(ps - 1);
    size_t adj_len = (size_t)len + (size_t)(addr - aligned);
    if (msync((void*)aligned, adj_len, MS_SYNC) != 0) {
        mylang_mmap_set_errno("msync failed");
        return 0;
    }
    return 1;
#endif
}

void mylang_mmap_unmap(void* raw) {
    if (!raw) return;
    MylangMmapHandle* h = (MylangMmapHandle*)raw;
    if (h->closed) return;
    h->closed = 1;
#ifdef _WIN32
    if (h->view) {
        UnmapViewOfFile(h->view);
        h->view = NULL;
    }
    if (h->hMap) {
        CloseHandle(h->hMap);
        h->hMap = NULL;
    }
    if (h->hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(h->hFile);
        h->hFile = INVALID_HANDLE_VALUE;
    }
#else
    if (h->view && h->size > 0) {
        munmap(h->view, (size_t)h->size);
        h->view = NULL;
    }
    if (h->fd >= 0) {
        close(h->fd);
        h->fd = -1;
    }
#endif
    h->size = 0;
}

void mylang_mmap_close(void* raw) {
    if (!raw) return;
    mylang_mmap_unmap(raw);
    free(raw);
}

void* mylang_vmem_alloc(int64_t size, int32_t prot) {
    mylang_mmap_set_err("");
    if (size <= 0) {
        mylang_mmap_set_err("vmem_alloc: size must be > 0");
        return NULL;
    }
#ifdef _WIN32
    DWORD wp = mylang_mmap_win_prot(prot);
    void* p = VirtualAlloc(NULL, (SIZE_T)size, MEM_COMMIT | MEM_RESERVE, wp);
    if (!p) {
        mylang_mmap_set_win_err("VirtualAlloc failed");
        return NULL;
    }
    return p;
#else
    int pp = mylang_mmap_posix_prot(prot);
    void* p = mmap(NULL, (size_t)size, pp, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        mylang_mmap_set_errno("mmap anonymous failed");
        return NULL;
    }
    return p;
#endif
}

int32_t mylang_vmem_protect(void* p, int64_t size, int32_t prot) {
    mylang_mmap_set_err("");
    if (!p || size <= 0) {
        mylang_mmap_set_err("vmem_protect: invalid pointer or size");
        return 0;
    }
#ifdef _WIN32
    DWORD wp = mylang_mmap_win_prot(prot);
    DWORD old_prot = 0;
    if (!VirtualProtect(p, (SIZE_T)size, wp, &old_prot)) {
        mylang_mmap_set_win_err("VirtualProtect failed");
        return 0;
    }
    if (prot & 4) {
        FlushInstructionCache(GetCurrentProcess(), p, (SIZE_T)size);
    }
    return 1;
#else
    int pp = mylang_mmap_posix_prot(prot);
    if (mprotect(p, (size_t)size, pp) != 0) {
        mylang_mmap_set_errno("mprotect failed");
        return 0;
    }
    if (prot & 4) {
        __builtin___clear_cache((char*)p, (char*)p + size);
    }
    return 1;
#endif
}

int32_t mylang_vmem_free(void* p, int64_t size) {
    mylang_mmap_set_err("");
    if (!p) return 1;
#ifdef _WIN32
    (void)size;
    if (!VirtualFree(p, 0, MEM_RELEASE)) {
        mylang_mmap_set_win_err("VirtualFree failed");
        return 0;
    }
    return 1;
#else
    if (size <= 0) return 0;
    if (munmap(p, (size_t)size) != 0) {
        mylang_mmap_set_errno("munmap failed");
        return 0;
    }
    return 1;
#endif
}

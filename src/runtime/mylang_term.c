/* Cross-platform terminal helpers for lib/term.myl (Windows Console API + POSIX termios/ioctl). */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <conio.h>
#include <io.h>
#else
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

static char* mylang_term_dup(const char* s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char* out = (char*)mylang_alloc(n + 1);
  if (!out) return (char*)"";
  memcpy(out, s, n + 1);
  return out;
}

int32_t mylang_term_enable_ansi(void) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
  HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
  if (hOut != INVALID_HANDLE_VALUE && hOut != NULL) {
    DWORD mode = 0;
    if (GetConsoleMode(hOut, &mode)) {
      mode |= 0x0004; /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */
      SetConsoleMode(hOut, mode);
    }
  }
  HANDLE hErr = GetStdHandle(STD_ERROR_HANDLE);
  if (hErr != INVALID_HANDLE_VALUE && hErr != NULL) {
    DWORD mode = 0;
    if (GetConsoleMode(hErr, &mode)) {
      mode |= 0x0004; /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */
      SetConsoleMode(hErr, mode);
    }
  }
  return 1;
#else
  return 1;
#endif
}

int32_t mylang_term_is_tty(int32_t fd) {
#ifdef _WIN32
  return _isatty(fd) ? 1 : 0;
#else
  return isatty(fd) ? 1 : 0;
#endif
}

int32_t mylang_term_cols(void) {
#ifdef _WIN32
  CONSOLE_SCREEN_BUFFER_INFO csbi;
  HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
  if (hOut != INVALID_HANDLE_VALUE && hOut != NULL &&
      GetConsoleScreenBufferInfo(hOut, &csbi)) {
    int32_t cols = (int32_t)(csbi.srWindow.Right - csbi.srWindow.Left + 1);
    if (cols > 0) return cols;
  }
  return 80;
#else
  struct winsize ws;
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
    return (int32_t)ws.ws_col;
  }
  return 80;
#endif
}

int32_t mylang_term_rows(void) {
#ifdef _WIN32
  CONSOLE_SCREEN_BUFFER_INFO csbi;
  HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
  if (hOut != INVALID_HANDLE_VALUE && hOut != NULL &&
      GetConsoleScreenBufferInfo(hOut, &csbi)) {
    int32_t rows = (int32_t)(csbi.srWindow.Bottom - csbi.srWindow.Top + 1);
    if (rows > 0) return rows;
  }
  return 24;
#else
  struct winsize ws;
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0) {
    return (int32_t)ws.ws_row;
  }
  return 24;
#endif
}

#ifdef _WIN32
static int mylang_term_raw_saved = 0;
static DWORD mylang_term_orig_in_mode = 0;
#else
static int mylang_term_raw_saved = 0;
static struct termios mylang_term_orig_termios;
#endif

int32_t mylang_term_set_raw(int32_t enable) {
#ifdef _WIN32
  HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
  if (hIn == INVALID_HANDLE_VALUE || hIn == NULL) return 0;
  if (enable) {
    if (!mylang_term_raw_saved) {
      if (!GetConsoleMode(hIn, &mylang_term_orig_in_mode)) return 0;
      mylang_term_raw_saved = 1;
    }
    DWORD raw = mylang_term_orig_in_mode;
    raw &= ~(DWORD)(ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT);
    return SetConsoleMode(hIn, raw) ? 1 : 0;
  } else {
    if (!mylang_term_raw_saved) return 1;
    return SetConsoleMode(hIn, mylang_term_orig_in_mode) ? 1 : 0;
  }
#else
  if (enable) {
    if (!mylang_term_raw_saved) {
      if (tcgetattr(STDIN_FILENO, &mylang_term_orig_termios) != 0) return 0;
      mylang_term_raw_saved = 1;
    }
    struct termios raw = mylang_term_orig_termios;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | ISIG | IEXTEN);
    raw.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    return tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == 0 ? 1 : 0;
  } else {
    if (!mylang_term_raw_saved) return 1;
    return tcsetattr(STDIN_FILENO, TCSAFLUSH, &mylang_term_orig_termios) == 0 ? 1 : 0;
  }
#endif
}

int32_t mylang_term_key_available(void) {
#ifdef _WIN32
  return _kbhit() ? 1 : 0;
#else
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(STDIN_FILENO, &fds);
  struct timeval tv;
  tv.tv_sec = 0;
  tv.tv_usec = 0;
  return select(STDIN_FILENO + 1, &fds, NULL, NULL, &tv) > 0 ? 1 : 0;
#endif
}

const char* mylang_term_read_key(void) {
#ifdef _WIN32
  int ch = _getch();
  if (ch == 0 || ch == 0xE0) {
    int ext = _getch();
    switch (ext) {
      case 72: return mylang_term_dup("up");
      case 80: return mylang_term_dup("down");
      case 75: return mylang_term_dup("left");
      case 77: return mylang_term_dup("right");
      case 71: return mylang_term_dup("home");
      case 79: return mylang_term_dup("end");
      case 73: return mylang_term_dup("pgup");
      case 81: return mylang_term_dup("pgdn");
      case 82: return mylang_term_dup("insert");
      case 83: return mylang_term_dup("delete");
      case 59: return mylang_term_dup("f1");
      case 60: return mylang_term_dup("f2");
      case 61: return mylang_term_dup("f3");
      case 62: return mylang_term_dup("f4");
      case 63: return mylang_term_dup("f5");
      case 64: return mylang_term_dup("f6");
      case 65: return mylang_term_dup("f7");
      case 66: return mylang_term_dup("f8");
      case 67: return mylang_term_dup("f9");
      case 68: return mylang_term_dup("f10");
      case 133: return mylang_term_dup("f11");
      case 134: return mylang_term_dup("f12");
      default: return mylang_term_dup("");
    }
  }
  if (ch == 13 || ch == 10) return mylang_term_dup("enter");
  if (ch == 9) return mylang_term_dup("tab");
  if (ch == 8 || ch == 127) return mylang_term_dup("backspace");
  if (ch == 27) return mylang_term_dup("esc");
  if (ch == 32) return mylang_term_dup("space");
  if (ch >= 1 && ch <= 26) {
    char buf[8];
    buf[0] = 'c'; buf[1] = 't'; buf[2] = 'r'; buf[3] = 'l';
    buf[4] = '+'; buf[5] = (char)('a' + (ch - 1)); buf[6] = '\0';
    return mylang_term_dup(buf);
  }
  if (ch >= 33 && ch <= 126) {
    char buf[2];
    buf[0] = (char)ch;
    buf[1] = '\0';
    return mylang_term_dup(buf);
  }
  return mylang_term_dup("");
#else
  unsigned char c = 0;
  ssize_t n = read(STDIN_FILENO, &c, 1);
  if (n <= 0) return mylang_term_dup("");
  if (c == 13 || c == 10) return mylang_term_dup("enter");
  if (c == 9) return mylang_term_dup("tab");
  if (c == 127 || c == 8) return mylang_term_dup("backspace");
  if (c == 32) return mylang_term_dup("space");
  if (c == 27) {
    if (!mylang_term_key_available()) return mylang_term_dup("esc");
    unsigned char seq[4] = {0, 0, 0, 0};
    if (read(STDIN_FILENO, &seq[0], 1) <= 0) return mylang_term_dup("esc");
    if (seq[0] == '[') {
      if (read(STDIN_FILENO, &seq[1], 1) <= 0) return mylang_term_dup("esc");
      if (seq[1] == 'A') return mylang_term_dup("up");
      if (seq[1] == 'B') return mylang_term_dup("down");
      if (seq[1] == 'C') return mylang_term_dup("right");
      if (seq[1] == 'D') return mylang_term_dup("left");
      if (seq[1] == 'H') return mylang_term_dup("home");
      if (seq[1] == 'F') return mylang_term_dup("end");
      if (seq[1] >= '1' && seq[1] <= '6') {
        if (read(STDIN_FILENO, &seq[2], 1) > 0 && seq[2] == '~') {
          if (seq[1] == '1') return mylang_term_dup("home");
          if (seq[1] == '2') return mylang_term_dup("insert");
          if (seq[1] == '3') return mylang_term_dup("delete");
          if (seq[1] == '4') return mylang_term_dup("end");
          if (seq[1] == '5') return mylang_term_dup("pgup");
          if (seq[1] == '6') return mylang_term_dup("pgdn");
        }
      }
    }
    return mylang_term_dup("esc");
  }
  if (c >= 1 && c <= 26) {
    char buf[8];
    buf[0] = 'c'; buf[1] = 't'; buf[2] = 'r'; buf[3] = 'l';
    buf[4] = '+'; buf[5] = (char)('a' + (c - 1)); buf[6] = '\0';
    return mylang_term_dup(buf);
  }
  if (c >= 33 && c <= 126) {
    char buf[2];
    buf[0] = (char)c;
    buf[1] = '\0';
    return mylang_term_dup(buf);
  }
  return mylang_term_dup("");
#endif
}

static int32_t mylang_term_color_flag = 1;

int32_t mylang_term_color_enabled_get(void) {
  return mylang_term_color_flag;
}

void mylang_term_color_enabled_set(int32_t enabled) {
  mylang_term_color_flag = enabled ? 1 : 0;
}

const char* mylang_term_read_key_timeout(int32_t timeout_ms) {
  if (timeout_ms <= 0) {
    return mylang_term_key_available() ? mylang_term_read_key() : mylang_term_dup("");
  }
#ifdef _WIN32
  ULONGLONG deadline = GetTickCount64() + (ULONGLONG)timeout_ms;
  while (1) {
    if (_kbhit()) return mylang_term_read_key();
    ULONGLONG now = GetTickCount64();
    if (now >= deadline) return mylang_term_dup("");
    ULONGLONG rem = deadline - now;
    Sleep(rem > 5 ? 5 : (DWORD)rem);
  }
#else
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(STDIN_FILENO, &fds);
  struct timeval tv;
  tv.tv_sec = timeout_ms / 1000;
  tv.tv_usec = (timeout_ms % 1000) * 1000;
  if (select(STDIN_FILENO + 1, &fds, NULL, NULL, &tv) > 0) {
    return mylang_term_read_key();
  }
  return mylang_term_dup("");
#endif
}

const char* mylang_term_read_password(const char* prompt) {
  if (prompt && prompt[0]) {
    fputs(prompt, stdout);
    fflush(stdout);
  }
#ifdef _WIN32
  HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
  DWORD orig = 0;
  int changed = 0;
  if (hIn != INVALID_HANDLE_VALUE && hIn != NULL && GetConsoleMode(hIn, &orig)) {
    SetConsoleMode(hIn, orig & ~(DWORD)ENABLE_ECHO_INPUT);
    changed = 1;
  }
  char buf[1024];
  size_t len = 0;
  if (fgets(buf, sizeof(buf), stdin)) {
    len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
      buf[--len] = '\0';
    }
  } else {
    buf[0] = '\0';
  }
  if (changed) {
    SetConsoleMode(hIn, orig);
    fputc('\n', stdout);
    fflush(stdout);
  }
  return mylang_term_dup(buf);
#else
  struct termios orig;
  int changed = 0;
  if (tcgetattr(STDIN_FILENO, &orig) == 0) {
    struct termios noecho = orig;
    noecho.c_lflag &= ~(tcflag_t)ECHO;
    tcsetattr(STDIN_FILENO, TCSANOW, &noecho);
    changed = 1;
  }
  char buf[1024];
  size_t len = 0;
  if (fgets(buf, sizeof(buf), stdin)) {
    len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
      buf[--len] = '\0';
    }
  } else {
    buf[0] = '\0';
  }
  if (changed) {
    tcsetattr(STDIN_FILENO, TCSANOW, &orig);
    fputc('\n', stdout);
    fflush(stdout);
  }
  return mylang_term_dup(buf);
#endif
}

#!/usr/bin/env bash
set -u

missing=0

check_tool() {
  local cmd="$1"
  local label="$2"
  local ver_flag="${3:---version}"
  if command -v "$cmd" >/dev/null 2>&1; then
    local ver
    ver="$("$cmd" "$ver_flag" 2>&1 | head -n 1)"
    printf "[OK]      %-26s %s\n" "$label" "$ver"
  else
    printf "[MISSING] %-26s (%s)\n" "$label" "$cmd"
    missing=1
  fi
}

check_optional() {
  local cmd="$1"
  local label="$2"
  local ver_flag="${3:---version}"
  if command -v "$cmd" >/dev/null 2>&1; then
    local ver
    ver="$("$cmd" "$ver_flag" 2>&1 | head -n 1)"
    printf "[OK]      %-26s %s\n" "$label" "$ver"
  else
    printf "[WARN]    %-26s (%s not found)\n" "$label" "$cmd"
  fi
}

echo "=== HemoPulse Environment Check ==="
if [ -r /etc/os-release ]; then
  . /etc/os-release
  printf "[INFO]    %-26s %s\n" "OS" "${PRETTY_NAME:-unknown}"
fi
printf "[INFO]    %-26s %s\n" "Kernel" "$(uname -r)"
printf "[INFO]    %-26s %s\n" "Git branch" "$(git rev-parse --abbrev-ref HEAD 2>/dev/null || echo 'not a git repo')"

echo ""
echo "--- Core Build & Embedded Toolchain ---"
check_tool git "Git"
check_tool make "Make"
check_tool gcc "Host GCC"
check_tool arm-none-eabi-gcc "ARM GCC"
check_tool arm-none-eabi-size "ARM size"
check_tool arm-none-eabi-objdump "ARM objdump"
check_tool arm-none-eabi-nm "ARM nm"
check_tool qemu-system-arm "QEMU ARM"

echo ""
echo "--- Analysis & Python Tooling ---"
check_tool python3 "Python 3"
check_optional bear "Bear"
check_optional cppcheck "cppcheck"
check_optional pytest "pytest"
check_optional ruff "ruff"

echo ""
echo "--- Pinned third_party/ Commits ---"
check_commit() {
  local file="$1"
  local expected="$2"
  if [ -f "$file" ]; then
    local actual
    actual="$(tr -d '[:space:]' < "$file")"
    if [ "$actual" = "$expected" ]; then
      printf "[OK]      %-26s %s\n" "$file" "$actual"
    else
      printf "[MISMATCH] %-25s expected %s, got %s\n" "$file" "$expected" "$actual"
      missing=1
    fi
  else
    printf "[MISSING] %-26s\n" "$file"
    missing=1
  fi
}

check_commit "third_party/FreeRTOS-Kernel.COMMIT" "9b777ae5c5b8e9e456065a00294d1e5f5f9facf5"
check_commit "third_party/Unity.COMMIT" "b6763fbd9cedfacaa89e2ad9fd00d615a234e355"

echo ""
if [ "$missing" -ne 0 ]; then
  echo "Result: FAIL (one or more required tools or pinned commits missing)"
  exit 1
fi
echo "Result: PASS"
exit 0

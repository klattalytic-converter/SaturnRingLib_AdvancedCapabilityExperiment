#!/bin/sh
# Compile and link a tiny SRL project that includes one extra module's header.
# Usage: module-smoke.sh <module> <header> [makefile-lines]
# Run from the repository root with the SH-2 toolchain on PATH.
set -e
module=$1
header=$2
extra=$3
dir=Projects/smoke-$(echo "$module" | tr " " "-")

rm -rf "$dir"
mkdir -p "$dir/src"

# Reuse the STL sample's makefile settings, then add the module under test.
sed -e 's/^CD_NAME = .*/CD_NAME = SMOKE/' \
    -e 's|^SRL_INSTALL_ROOT ?= .*|SRL_INSTALL_ROOT ?= ../..|' \
    Samples/STL/makefile > "$dir/makefile.base"
{
  grep -v '^include \$(SDK_ROOT)/shared.mk' "$dir/makefile.base" | grep -v '^SDK_ROOT'
  echo "MODULES_EXTRA = $module"
  [ -n "$extra" ] && printf '%s\n' "$extra"
  echo 'SDK_ROOT = $(SRL_INSTALL_ROOT)/saturnringlib'
  echo 'include $(SDK_ROOT)/shared.mk'
} > "$dir/makefile"
rm "$dir/makefile.base"

cat > "$dir/src/main.cxx" <<CXX
#include <srl.hpp>
#include <$header>

int main()
{
    SRL::Core::Initialize(SRL::Types::HighColor::Colors::Black);
    while (true)
    {
        SRL::Core::Synchronize();
    }
    return 0;
}
CXX

make -C "$dir" SRL_INSTALL_ROOT=../.. compile_objects

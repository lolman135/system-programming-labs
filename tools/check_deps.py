import os
import re
import sys

LAYERS = ["Interfaces", "Devices", "App", "Os", "Platform", "Core"]

ALLOWED = {
    "Interfaces": {"Interfaces"},
    "Devices": {"Interfaces", "Devices"},
    "App": {"Interfaces", "Devices", "App"},
    "Os": {"Interfaces", "Devices", "App", "Os", "RTOS"},
    "Platform": {"Interfaces", "Platform", "Core", "HAL"},
    "Core": {"Interfaces", "Devices", "App", "Os", "Platform", "Core", "HAL", "RTOS"},
}

PORTABLE = {"Interfaces", "Devices", "App"}

STD_HEADERS = {
    "stdint.h", "stddef.h", "stdbool.h", "stdarg.h", "string.h", "inttypes.h", "limits.h",
}

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.M)


def index_headers(fw):
    owner = {}
    for layer in LAYERS:
        inc = os.path.join(fw, layer, "Inc")
        if os.path.isdir(inc):
            for name in os.listdir(inc):
                if name.endswith(".h"):
                    owner.setdefault(name, layer)
    for base in ("Drivers/STM32C0xx_HAL_Driver/Inc", "Drivers/STM32C0xx_HAL_Driver/Inc/Legacy",
                 "Drivers/CMSIS/Device/ST/STM32C0xx/Include", "Drivers/CMSIS/Include"):
        d = os.path.join(fw, base)
        if os.path.isdir(d):
            for name in os.listdir(d):
                if name.endswith(".h"):
                    owner.setdefault(name, "HAL")
    for base in ("Middlewares/FreeRTOS/include", "Middlewares/FreeRTOS/portable/GCC/ARM_CM0"):
        d = os.path.join(fw, base)
        if os.path.isdir(d):
            for name in os.listdir(d):
                if name.endswith(".h"):
                    owner.setdefault(name, "RTOS")
    return owner


def sources(fw, layer):
    for sub in ("Inc", "Src"):
        d = os.path.join(fw, layer, sub)
        if not os.path.isdir(d):
            continue
        for name in sorted(os.listdir(d)):
            if name.endswith((".c", ".h")):
                yield os.path.join(d, name)


def check(fw):
    owner = index_headers(fw)
    errors = []
    edges = set()
    for layer in LAYERS:
        for path in sources(fw, layer):
            with open(path, encoding="utf-8", errors="replace") as f:
                text = f.read()
            rel = os.path.relpath(path, fw)
            for m in INCLUDE_RE.finditer(text):
                kind, name = m.group(1), os.path.basename(m.group(2))
                line = text.count("\n", 0, m.start()) + 1
                if kind == "<":
                    if layer in PORTABLE and name not in STD_HEADERS:
                        errors.append("%s:%d: <%s> is not an allowed standard header for layer %s" % (rel, line, name, layer))
                    continue
                target = owner.get(name)
                if target is None and layer not in PORTABLE:
                    continue
                if target is None:
                    errors.append("%s:%d: \"%s\" is not provided by any known layer" % (rel, line, name))
                    continue
                edges.add((layer, target))
                if target not in ALLOWED[layer]:
                    errors.append("%s:%d: %s must not include %s header \"%s\"" % (rel, line, layer, target, name))
    return errors, edges


def main():
    fw = sys.argv[1] if len(sys.argv) > 1 else "firmware"
    errors, edges = check(fw)
    for a, b in sorted(edges):
        if a != b:
            print("edge %s -> %s" % (a, b))
    for e in errors:
        print("ERROR " + e)
    print("check-deps: %d violation(s)" % len(errors))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Fails the build when a source file includes from a layer it must not depend on.

Allowed dependencies (each layer may also include itself):
  util            -> (nothing)
  domain          -> util
  application     -> domain, util
  infrastructure  -> application, domain, util
  transport       -> application, domain, util        (NOT infrastructure)
  bootstrap       -> every layer
Domain and application must not include operating-system headers.
"""
import os, re, sys

ALLOWED = {
    "util": {"util"},
    "domain": {"domain", "util"},
    "application": {"application", "domain", "util"},
    "infrastructure": {"infrastructure", "application", "domain", "util"},
    "transport": {"transport", "application", "domain", "util"},
    "bootstrap": {"bootstrap", "transport", "infrastructure", "application", "domain", "util"},
}
OS_HEADERS = re.compile(r'#\s*include\s*<(sys/[^>]+|unistd\.h|fcntl\.h|signal\.h|netinet/[^>]+|arpa/[^>]+|poll\.h|dirent\.h)>')
LOCAL = re.compile(r'#\s*include\s*"([a-z_]+)/[^"]+"')


def check(files):
    """files: iterable of (path, layer, text). Returns a list of violation strings."""
    problems = []
    for path, layer, text in files:
        for n, line in enumerate(text.splitlines(), 1):
            m = LOCAL.search(line)
            if m and m.group(1) in ALLOWED and m.group(1) not in ALLOWED[layer]:
                problems.append(f"{path}:{n}: layer '{layer}' must not include from '{m.group(1)}'")
            if layer in ("domain", "application") and OS_HEADERS.search(line):
                problems.append(f"{path}:{n}: layer '{layer}' must not include OS headers")
    return problems


def load(src):
    out = []
    for layer in ALLOWED:
        base = os.path.join(src, layer)
        for root, _, names in os.walk(base):
            for name in names:
                if name.endswith((".hpp", ".cpp", ".h")):
                    p = os.path.join(root, name)
                    out.append((os.path.relpath(p, src), layer, open(p, encoding="utf-8").read()))
    return out


def self_test():
    bad = [("application/x.cpp", "application", '#include "infrastructure/epoll_loop.hpp"\n#include <unistd.h>\n'),
           ("transport/y.cpp", "transport", '#include "infrastructure/engine_pool.hpp"\n'),
           ("domain/z.hpp", "domain", '#include "application/ports.hpp"\n')]
    good = [("transport/ok.cpp", "transport", '#include "application/ports.hpp"\n#include <sys/socket.h>\n'),
            ("bootstrap/main.cpp", "bootstrap", '#include "infrastructure/engine_pool.hpp"\n')]
    assert len(check(bad)) == 4, check(bad)
    assert check(good) == []


if __name__ == "__main__":
    self_test()
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src")
    problems = check(load(src))
    for p in problems:
        print("LAYER VIOLATION:", p)
    if problems:
        sys.exit(1)
    print("layer check passed")

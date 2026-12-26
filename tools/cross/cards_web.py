"""Cross-build the fixed, offline WebView test producer for the P0 guest."""
import sys

from orbit_web import INTERPRETERS, compile_wpe


def build(arch):
    return compile_wpe(arch, "cards-runtime", ("orbit/cards-runtime.cpp",), fixtures=True).read_bytes()


if __name__ == "__main__":
    for target in sys.argv[1:] or INTERPRETERS:
        build(target)

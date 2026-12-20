#!/usr/bin/env python3
"""Checks that the universal macOS app runs on both processors and on the oldest macOS it names.

usage: check-app.py <app> --target 12.0 [--sdk <MacOSX12.x.sdk>]
       check-app.py --write-list <old SDK> <new SDK> > newer-than-12.txt

Every program and library in the app has to hold arm64 and x86_64, ask for no macOS newer than the
target, and load nothing from outside the app but macOS's own libraries. None may need a function
that macOS got after the target: the compiler refuses Apple's marked ones, and newer-than-12.txt
lists what /usr/lib got since, marked or not. An old SDK checks every symbol of every framework.
"""

import argparse
import os
import plistlib
import re
import subprocess
import sys

ARCHS = ("arm64", "x86_64")
LIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "newer-than-12.txt")


def output(*command):
    return subprocess.run(command, check=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout.decode("utf-8", "replace")


def version(text):
    return tuple(int(part) for part in text.split(".")) + (0,) * (3 - len(text.split(".")))


class Sdk:
    """What the libraries of an SDK export, from its .tbd files."""

    def __init__(self, root):
        self.root = root
        self.documents = {}
        self.read = set()

    def load(self, name):
        if name in self.read:
            return
        self.read.add(name)
        path = self.root + (name[: -len(".dylib")] if name.endswith(".dylib") else name) + ".tbd"
        if not os.path.exists(path):
            return
        with open(path, encoding="utf-8") as file:
            text = file.read()
        if not text.startswith("--- !tapi-tbd"):
            sys.exit(path + " is in a format this script can't read")
        for document in re.split(r"^--- ", text, flags=re.M)[1:]:
            own = re.search(r"^install-name:\s*'?([^'\n]+)'?", document, re.M).group(1).strip()
            exports, others = {arch: set() for arch in ARCHS}, set()
            section, targets = "", []
            for match in re.finditer(r"^([a-z-]+):|([a-z-]+):\s*\[(.*?)\]", document, re.M | re.S):
                if match.group(1):
                    section = match.group(1)
                    if section != "targets" and not match.group(2):
                        continue
                key, words = match.group(2), [word.strip().strip("'\"") for word in (match.group(3) or "").split(",")]
                if key == "targets":
                    targets = words
                elif key == "libraries" and section == "reexported-libraries":
                    others.update(words)
                elif section in ("exports", "reexports") and key:
                    form = {"symbols": ["%s"], "weak-symbols": ["%s"], "thread-local-symbols": ["%s"], "objc-ivars": ["_OBJC_IVAR_$_%s"],
                            "objc-classes": ["_OBJC_CLASS_$_%s", "_OBJC_METACLASS_$_%s"], "objc-eh-types": ["_OBJC_EHTYPE_$_%s"]}.get(key, [])
                    for arch in ARCHS:
                        if any(target.startswith(arch) for target in targets):
                            exports[arch].update(pattern % word for word in words for pattern in form)
            # The libraries inside of another one's file come after it and may have files of their own
            self.documents.setdefault(own, (exports, others))

    def has_library(self, name):
        self.load(name)
        return name in self.documents

    def symbols(self, name, arch, seen=None):
        seen = set() if seen is None else seen
        if name in seen or not self.has_library(name):
            return set()
        seen.add(name)
        exports, others = self.documents[name]
        found = set(exports[arch])
        for other in others:
            found |= self.symbols(other, arch, seen)
        return found


def write_list(old, new):
    old, new = Sdk(old.rstrip("/")), Sdk(new.rstrip("/"))
    print("# What the libraries in /usr/lib got after macOS 12, made by check-app.py --write-list")
    for name in ("libSystem.B", "libc++.1", "libc++abi", "libobjc.A"):
        path = "/usr/lib/" + name + ".dylib"
        if not new.has_library(path):
            sys.exit(path + " is not in the new SDK")
        added = {arch: new.symbols(path, arch) - old.symbols(path, arch) for arch in ARCHS}
        for symbol in sorted(set().union(*added.values())):
            if not symbol.startswith("$ld$"):
                archs = [arch for arch in ARCHS if symbol in added[arch]]
                print(archs[0] if len(archs) == 1 else "both", path, symbol)


def short(name):
    """The name nm gives a library: libSystem for /usr/lib/libSystem.B.dylib."""
    leaf = os.path.basename(name)
    return leaf.split(".")[0] if leaf.startswith("lib") and ".dylib" in leaf else leaf


class Check:
    def __init__(self, app, target, sdk):
        self.app = os.path.realpath(app)
        self.target = target
        self.sdk = Sdk(sdk.rstrip("/")) if sdk else None
        self.errors = []
        self.newer = set()
        with open(LIST, encoding="utf-8") as file:
            for line in file:
                if not line.startswith("#"):
                    archs, library, symbol = line.split()
                    self.newer.update((arch, library, symbol) for arch in (ARCHS if archs == "both" else [archs]))

    def error(self, path, text):
        self.errors.append("%s: %s" % (os.path.relpath(path, self.app), text))

    def files(self):
        for folder, _, names in os.walk(self.app):
            for name in names:
                path = os.path.join(folder, name)
                if os.path.islink(path):
                    continue
                with open(path, "rb") as file:
                    magic = file.read(4)
                if magic in (b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf", b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe"):
                    yield path

    def run(self):
        with open(os.path.join(self.app, "Contents", "Info.plist"), "rb") as file:
            info = plistlib.load(file)
        self.main = os.path.join(self.app, "Contents", "MacOS", info["CFBundleExecutable"])
        if version(info.get("LSMinimumSystemVersion", "0")) != version(self.target):
            self.error(os.path.join(self.app, "Contents", "Info.plist"), "asks for macOS %s, not %s" % (info.get("LSMinimumSystemVersion"), self.target))
        files = list(self.files())
        if self.main not in files:
            self.error(self.main, "is not a program")
        for path in files:
            archs = output("lipo", "-archs", path).split()
            if sorted(archs) != sorted(ARCHS):
                self.error(path, "is built for %s only" % " ".join(archs))
            for arch in archs:
                if arch in ARCHS:
                    self.check(path, arch)
        for error in self.errors:
            print(error, file=sys.stderr)
        if self.errors:
            sys.exit("The app would not run everywhere it has to: %d problems" % len(self.errors))
        print("%d programs and libraries: arm64 and x86_64, macOS %s, nothing from outside the app%s"
              % (len(files), self.target, ", every system symbol found in " + os.path.basename(self.sdk.root) if self.sdk else ""))

    def resolves(self, reference, path, program, rpaths):
        """Whether a name that starts with @ is a file in the app."""
        def expand(text):
            text = text.replace("@loader_path", os.path.dirname(path), 1) if text.startswith("@loader_path") else text
            return text.replace("@executable_path", os.path.dirname(program), 1) if text.startswith("@executable_path") else text
        if reference.startswith("@rpath/"):
            candidates = [expand(rpath) + reference[len("@rpath"):] for rpath in rpaths]
        else:
            candidates = [expand(reference)]
        return any(os.path.realpath(c).startswith(self.app + os.sep) and os.path.exists(c) for c in candidates)

    def check(self, path, arch):
        commands = output("otool", "-arch", arch, "-l", path).split("Load command ")[1:]
        libraries, rpaths, minimum = {}, [], None
        for command in commands:
            fields = dict(re.findall(r"^\s*(cmd|name|path|minos|version|platform) (.+?)(?: \(offset \d+\))?$", command, re.M))
            kind = fields.get("cmd")
            if kind in ("LC_LOAD_DYLIB", "LC_LOAD_WEAK_DYLIB", "LC_REEXPORT_DYLIB", "LC_LOAD_UPWARD_DYLIB", "LC_LAZY_LOAD_DYLIB"):
                libraries[fields["name"]] = kind == "LC_LOAD_WEAK_DYLIB"
            elif kind == "LC_RPATH":
                rpaths.append(fields["path"])
            elif kind == "LC_BUILD_VERSION":
                minimum = fields["minos"]
            elif kind == "LC_VERSION_MIN_MACOSX":
                minimum = fields["version"]
        if minimum is None or version(minimum) > version(self.target):
            self.error(path, "needs macOS %s (%s)" % (minimum, arch))

        for rpath in rpaths:
            if not rpath.startswith("@"):
                self.error(path, "looks for libraries in %s (%s)" % (rpath, arch))
        # Qt's web engine helper is a program of its own; all others are loaded by the app
        helper = re.match(r"(.*/QtWebEngineProcess\.app/Contents/MacOS)/", path)
        program = path if helper else self.main
        if path != self.main and not helper:
            main = output("otool", "-arch", arch, "-l", self.main)
            rpaths = rpaths + re.findall(r"^\s*path (.+) \(offset \d+\)$", main, re.M)
        for name in libraries:
            if name.startswith("@"):
                if not self.resolves(name, path, program, rpaths):
                    self.error(path, "loads %s, which is not in the app (%s)" % (name, arch))
            elif not name.startswith(("/usr/lib/", "/System/Library/")):
                self.error(path, "loads %s from outside the app (%s)" % (name, arch))

        system = {short(name): name for name in libraries if name.startswith("/")}
        for line in output("nm", "-arch", arch, "-m", "-u", path).splitlines():
            match = re.search(r"\(undefined(?: \[lazy bound\])?\) (weak )?(?:private )?external (\S+) \((?:dynamically looked up|from (.+?))\)$", line)
            if not match or match.group(1) or match.group(3) not in system:
                continue
            symbol, name = match.group(2), system[match.group(3)]
            if libraries[name]:
                continue
            if (arch, name, symbol) in self.newer:
                self.error(path, "needs %s of %s, which came after macOS %s (%s)" % (symbol, name, self.target, arch))
            elif self.sdk:
                if not self.sdk.has_library(name):
                    self.error(path, "loads %s, which %s doesn't have (%s)" % (name, os.path.basename(self.sdk.root), arch))
                elif symbol not in self.symbols_of(name, arch):
                    self.error(path, "needs %s of %s, which is not in %s (%s)" % (symbol, name, os.path.basename(self.sdk.root), arch))

    def symbols_of(self, name, arch, kept={}):
        if (name, arch) not in kept:
            kept[name, arch] = self.sdk.symbols(name, arch)
        return kept[name, arch]


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("app", nargs="?")
    parser.add_argument("--target", default="12.0")
    parser.add_argument("--sdk")
    parser.add_argument("--write-list", nargs=2, metavar=("OLD", "NEW"))
    options = parser.parse_args()
    if options.write_list:
        write_list(*options.write_list)
    elif options.app:
        Check(options.app, options.target, options.sdk).run()
    else:
        parser.error("name the app")

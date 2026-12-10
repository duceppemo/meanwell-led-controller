# PlatformIO pre-script: keep the builder's own folders (user name, project location) out
# of the binaries. Assert and log macros embed __FILE__, which is an absolute path on the
# build machine; -ffile-prefix-map rewrites it at compile time. Used by both firmwares.
Import("env")  # noqa: F821
import os

env = env  # noqa: F821


def variants(path):
    p = os.path.normpath(path)
    out = set()
    for s in (p, p.replace("\\", "/")):
        if len(s) > 1 and s[1] == ":":                     # Windows drive letter, either case
            for d in (s[0].lower(), s[0].upper()):
                out.add(d + s[1:])
                out.add("/" + d + s[1:])                    # some tools write /C:/...
        else:
            out.add(s)
    return out


# least specific first: GCC tries the maps in reverse order, so the last one given wins
maps = [(os.path.expanduser("~"), "~"),
        (env.subst("$PROJECT_CORE_DIR"), "~/.platformio"),
        (env.subst("$PROJECT_DIR"), ".")]
flags = []
for path, repl in maps:
    for v in sorted(variants(path), key=len, reverse=True):
        flags.append("-ffile-prefix-map=%s=%s" % (v, repl))
env.Append(CCFLAGS=flags)

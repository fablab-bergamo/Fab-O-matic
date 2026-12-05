"""Makes the project's -flto=auto work with the official espressif32 Arduino framework.

Registered twice in platformio.ini (pre: and post:), both steps are needed:

 * pre:  the Arduino core relies on linker --wrap (esp_panic_handler, log_printf...),
         which does not work on LTO objects, so the core sources using it are compiled with -fno-lto.
         Must be registered before the framework collects its sources.
 * post: the framework adds -fno-lto to LINKFLAGS inside a nested list, which build_unflags
         cannot reach; without removing it the link fails with "plugin needed to handle lto object".
         Must run after the framework has set its link flags.
"""

from SCons.Util import flatten

Import("env")  # pylint: disable=undefined-variable

NO_LTO = " -fno-lto"


def core_without_lto(env, node):
    """Compiles without LTO the core sources that define or call --wrap symbols."""
    try:
        with open(node.srcnode().get_abspath(), encoding="utf-8", errors="ignore") as source:
            content = source.read()
    except OSError:
        content = "__wrap_"
    if "__wrap_" not in content and "__real_" not in content:
        return node
    return env.Object(
        node,
        CCCOM=env["CCCOM"] + NO_LTO,
        CXXCOM=env["CXXCOM"] + NO_LTO,
    )


if not env.get("FABOMATIC_LTO_SETUP"):  # pylint: disable=undefined-variable
    env.Replace(FABOMATIC_LTO_SETUP=True)  # pylint: disable=undefined-variable
    env.AddBuildMiddleware(core_without_lto, "*framework-arduinoespressif32*cores*")  # pylint: disable=undefined-variable

env.Replace(LINKFLAGS=[flag for flag in flatten(env.get("LINKFLAGS", [])) if flag != "-fno-lto"])  # pylint: disable=undefined-variable

import os
import shlex

tbi = config.flexfat_tbi

config.name = "FlexFatSanitizer" + config.name_suffix
config.test_source_root = os.path.dirname(__file__)
config.suffixes = [".cpp"]
config.unsupported = config.target_os != "Linux"
config.environment["FLEXFAT_OPTIONS"] = "symbolize=0"

if tbi != "off":
    config.available_features.update(["tbi", "tbi-" + tbi])
if config.flexfat_right_align:
    config.available_features.add("right-align")
if config.flexfat_custom_config:
    config.available_features.add("custom-sizes")


def add_compiler(name, flags):
    command = [config.clang.strip(), "--driver-mode=g++"] + flags
    config.substitutions.append((name + " ", " " + shlex.join(command) + " "))


flexfat_flags = ["-fsanitize=flexfat", "-fsanitize-flexfat-tbi=" + tbi]
if config.flexfat_right_align:
    flexfat_flags.append("-fsanitize-flexfat-right-align")
add_compiler("%clangxx", [])
add_compiler("%clangxx_flexfat", flexfat_flags)

config_flags = ["-I" + os.path.join(config.compiler_rt_src_root, "lib")]
if tbi != "off":
    config_flags.append("-DFLEXFAT_TEMPORAL_TBI")
if config.flexfat_right_align:
    config_flags.append("-DFLEXFAT_RIGHT_ALIGN=1")
if config.flexfat_custom_config:
    generated = os.path.join(config.compiler_rt_obj_root, "lib", "flexfat")
    config_flags += ["-DFLEXFAT_CUSTOM_CONFIG", "-I" + generated]
config.substitutions.append(("%flexfat_config_flags", shlex.join(config_flags)))

# The shadow runtime has no mode suffix.
suffix = {"off": "", "shadow": "_tbi"}.get(tbi, "_tbi_" + tbi.replace("-", "_"))
if config.flexfat_right_align:
    suffix += "_right_align"
runtime = os.path.join(config.compiler_rt_libdir, f"libclang_rt.flexfat{suffix}.a")
config.substitutions.append(("%flexfat_runtime", shlex.quote(runtime)))

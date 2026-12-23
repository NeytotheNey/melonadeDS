"""glslcheck.py [DIR...]: checks every MELONADE_SHADER_DUMP program for built-ins before its work group size, and with glslc; then the core's Vulkan shaders."""
import glob, os, re, shutil, subprocess, sys


def find_glslc():
    # GLSLC if set, else the newest NDK's under ANDROID_HOME or ANDROID_SDK_ROOT, else glslc on the PATH.
    if os.environ.get('GLSLC'):
        return os.environ['GLSLC']
    sdk = os.environ.get('ANDROID_HOME') or os.environ.get('ANDROID_SDK_ROOT')
    if sdk:
        host, exe = ('windows-x86_64', 'glslc.exe') if sys.platform == 'win32' else ('linux-x86_64', 'glslc')
        found = glob.glob(os.path.join(sdk, 'ndk', '*', 'shader-tools', host, exe))
        if found:
            # ndk/<version>/shader-tools/<host>/glslc: the highest version, compared number by number
            return max(found, key=lambda f: [int(x) for x in re.findall(r'\d+', f.split(os.sep)[-4])])
    return shutil.which('glslc') or sys.exit('glslc not found: set GLSLC, or ANDROID_HOME to an SDK with an NDK')


GLSLC = find_glslc()
BUILTINS = re.compile(r'\bgl_(GlobalInvocationID|LocalInvocationID|LocalInvocationIndex|WorkGroupID|WorkGroupSize|NumWorkGroups)\b')
LAYOUT = re.compile(r'layout\s*\(\s*local_size_x[^)]*\)\s*in\s*;')


def strip_comments(s):
    s = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m.group(0)), s, flags=re.S)
    return re.sub(r'//[^\n]*', '', s)


def preprocess(path):
    # glslc's own preprocessor drops what #if leaves out, so the order check sees what the driver does
    out = subprocess.run([GLSLC, '-E', '-fshader-stage=compute', path], capture_output=True, text=True)
    return out.stdout if out.returncode == 0 else None


bad_order = []; bad_glslc = []; n = 0
for d in sys.argv[1:]:
    for path in sorted(glob.glob(os.path.join(d, '*.glsl'))):
        n += 1
        src = preprocess(path)
        if src is None:
            bad_glslc.append((path, 'preprocess failed'))
            src = open(path, encoding='utf-8').read()
        s = strip_comments(src)
        m = LAYOUT.search(s)
        first = BUILTINS.search(s)
        if m is None or (first and first.start() < m.start()):
            line = s[:first.start()].count('\n') + 1 if first else 0
            bad_order.append((os.path.basename(path), first.group(0) if first else 'no layout', line))
        out = subprocess.run([GLSLC, '-fshader-stage=compute', '--target-env=opengl', '-o', os.devnull, path],
                             capture_output=True, text=True)
        if out.returncode != 0:
            bad_glslc.append((os.path.basename(path), (out.stderr or out.stdout).strip().splitlines()[:3]))
print(f'{n} programs')
print(f'order: {len(bad_order)} with a compute built-in before the work group size')
for b in bad_order[:20]:
    print('  ', b)
print(f'glslc: {len(bad_glslc)} rejected')
for b in bad_glslc[:20]:
    print('  ', b)

VULKAN = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../melonDS-android-lib/src/shaders_vk/build_shaders.py')
sys.stdout.flush()
vulkan = subprocess.run([sys.executable, VULKAN, 'check']).returncode
sys.exit(1 if bad_order or bad_glslc or vulkan else 0)

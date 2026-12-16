import pathlib
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
TYPES = 'typedef unsigned long u64; typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8;\n'


def run(code, *extra):
    """Compile C with the payload's sources on the include path and run it; asserts fail the test."""
    with tempfile.TemporaryDirectory() as directory:
        path = pathlib.Path(directory)
        (path / 'test.c').write_text('#include <assert.h>\n#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n' + TYPES + code)
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-I', str(root / 'src'), str(path / 'test.c'),
                        *[str(root / 'src' / e) for e in extra], '-o', str(path / 'test')], check=True)
        subprocess.run([str(path / 'test')], check=True)

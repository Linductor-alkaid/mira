"""Clean Linux host matrix: python3 tests/consumer/check_contract.py NEW_DIRECTORY JOBS."""

import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys


CONSUMER = Path(__file__).resolve().parent
REPO = CONSUMER.parents[1]
FEATURES = ('PNG', 'OPENSSL', 'MBEDTLS')
OPERATIONS = ('start', 'resolve_turn', 'admit_turn', 'execute_turn', 'open_follow_ups',
              'confirm_follow_up', 'project_tools')
TYPES = ('AgentLoop', 'ConversationLoop', 'MiraRuntime', 'RecoveryPlanner',
         'DurableMemoryRecoveryHost', 'WorkflowRecoveryOrchestrator', 'WorkflowRuntime',
         'SqliteCheckpointStore', 'SqliteMemoryStore', 'RuntimeBaseline', 'TurnEngine')


def run(*args):
    subprocess.run(args, check=True)


def check_declarations(build, include, full):
    # Reuse main.cpp's real usage requirements, including transitive includes and defines.
    commands = json.loads((build / 'compile_commands.json').read_text())
    entry, = (c for c in commands if Path(c['file']) == CONSUMER / 'main.cpp')
    args = shlex.split(entry['command'])
    if args[-4::2] != ['-o', '-c'] or args[-1] != entry['file']:
        raise RuntimeError(f'Unexpected Ninja compile command: {args}')
    if str(include) not in entry['command'] or 'src/internal' in entry['command'] or (
            include != REPO / 'include' and str(REPO / 'include') in entry['command']):
        raise RuntimeError(f'Unexpected public include paths: {args}')
    for feature in FEATURES:
        if (f'-DMIRA_CONSUMER_HAS_{feature}' in args) != full:
            raise RuntimeError(f'Unexpected {feature} selection: {args}')

    headers = ''.join(f'#include <{p.relative_to(include)}>\n'
                      for p in sorted((include / 'mira').rglob('*.hpp')))
    compiler = args[:-4] + ['-fdiagnostics-color=never', '-fsyntax-only', '-x', 'c++', '-']

    def probe(code, missing=None):
        result = subprocess.run(compiler, cwd=entry['directory'], input=headers + code + '\n',
                                text=True, capture_output=True)
        if not missing:
            if result.returncode:
                raise RuntimeError(result.stderr)
            return
        errors = [line for line in result.stderr.splitlines() if 'error:' in line]
        # Missing includes, private members, overloads and unrelated errors must not pass.
        if (result.returncode != 1 or len(errors) != 1 or
                not re.search(rf"'{missing}' (is not a member of|in namespace .* does not name a type)"
                              rf"|no (member|type) named '{missing}'", errors[0])):
            raise RuntimeError(f'Expected only a missing declaration for {missing}: {result.stderr}')
        print(f'{build.name}: hidden {missing}: {errors[0]}', flush=True)

    probe('using Config = mira::ServiceConfig; auto member = &mira::ManagedConversation::receive;')
    for name in OPERATIONS:
        probe(f'auto member = &mira::ManagedConversation::{name};', name)
    for name in TYPES:
        probe(f'using Hidden = mira::{name};', name)


def check_variant(root, jobs, full):
    source, prefix, installed = root / 'source', root / 'prefix', root / 'installed'
    config = ['cmake', '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Debug', '-DCMAKE_CXX_FLAGS_DEBUG=-g0',
              '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON']
    options = [f'-DMIRA_WITH_{name}={"ON" if full else "OFF"}' for name in FEATURES]
    run(*config, '-S', CONSUMER, '-B', source, f'-DMIRA_SOURCE_DIR={REPO}',
        '-DBUILD_TESTING=OFF', '-DMIRA_BUILD_TESTS=OFF', '-DMIRA_BUILD_EXAMPLES=OFF', *options)
    targets = subprocess.check_output(['ninja', '-C', source, '-t', 'targets', 'all'], text=True)
    if re.search(r'^mira_(memory_chat|mcp_digest|\w+_test|\w+_fixture):', targets, re.M):
        raise RuntimeError('Unexpected example or test target')

    # Both consumers must build, link and run before any rejection counts.
    for build in (source, installed):
        if build == installed:
            run('cmake', '--install', source / 'mira', '--prefix', prefix)
            run('diff', '-r', REPO / 'include/mira', prefix / 'include/mira')
            run(*config, '-S', CONSUMER, '-B', installed, f'-DCMAKE_PREFIX_PATH={prefix}')
        run('cmake', '--build', build, '-j', jobs, '--target', 'mira_installed_consumer')
        exe = build / 'mira_installed_consumer'
        run(exe)
        libs = subprocess.check_output(['ldd', exe], text=True)
        print(libs, flush=True)
        libdir = source / 'mira' if build == source else prefix / 'lib'
        if 'not found' in libs or any((lib in libs) != full for lib in
                                      ('libssl.so', 'libpng', 'libmira_mbedtls_transport.so')):
            raise RuntimeError(f'Unexpected runtime dependencies: {exe}')
        if full and str(libdir / 'libmira_mbedtls_transport.so') not in libs:
            raise RuntimeError(f'Wrong Mbed TLS adapter: {exe}')

    for build, include, kairo in ((source, REPO / 'include', REPO / 'third_party/kairo/include'),
                                  (installed, prefix / 'include', prefix / 'include')):
        headers = root / f'{build.name}-headers'
        run(*config, '-S', REPO / 'tests/headers', '-B', headers,
            f'-DMIRA_INCLUDE_DIR={include}', f'-DKAIRO_INCLUDE_DIR={kairo}')
        run('cmake', '--build', headers, '-j', jobs)
        check_declarations(build, include, full)
    print(f'Passed: {root}', flush=True)


if __name__ == '__main__':
    _, directory, parallel = sys.argv
    output = Path(directory).resolve()
    output.mkdir(parents=True, exist_ok=False)
    os.environ['LC_ALL'] = 'C'
    for key in ('CPATH', 'CPLUS_INCLUDE_PATH', 'CMAKE_PREFIX_PATH', 'LD_LIBRARY_PATH'):
        os.environ.pop(key, None)
    check_variant(output / 'full', parallel, True)
    check_variant(output / 'minimal', parallel, False)

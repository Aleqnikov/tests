import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const dist = resolve(process.argv[2] || 'build-web/dist');
const { default: createVerifier } = await import(pathToFileURL(resolve(dist, 'vfy.mjs')));
const verifier = await createVerifier({ locateFile: name => resolve(dist, name) });

for (const [name, expected] of Object.entries({
    gcd: 'PROVED', derivative: 'PROVED', simplify: 'PROVED',
    wrong_gcd: 'FAILED', wrong_derivative: 'FAILED', wrong_simplify: 'FAILED',
})) {
    const filename = name + '.vfy';
    const source = await readFile(resolve(dist, 'samples', filename), 'utf8');
    const result = verifier.verify(source, filename, false);
    assert.equal(result.verdict, expected, name + ': ' + JSON.stringify(result));
    assert.ok(result.conditions.length > 0, name);
    if (expected === 'FAILED') {
        const failure = result.conditions.find(vc => vc.status === 'SAT');
        assert.ok(failure?.line > 0 && failure.values.length > 0, name);
        assert.ok(result.report.includes('COUNTEREXAMPLES'), name);
    }
    console.log(filename + ': ' + result.verdict);
}

const invalid = verifier.verify('function', 'error.vfy', false);
assert.equal(invalid.error.stage, 'Синтаксический анализ');
assert.equal(invalid.error.line, 1);

const boolean = verifier.verify(
    'function f(a: int) -> int requires a > 0; ensures a > 0; { return 0; }',
    'boolean.vfy', true,
);
assert.equal(boolean.verdict, 'PROVED');
assert.equal(boolean.conditions[0].crossCheck.dpll, 'UNSAT');
assert.equal(boolean.conditions[0].crossCheck.z3, 'UNSAT');
console.log('Диагностика, повторная проверка и DPLL: OK');

import createVerifier from './vfy.mjs';

let modulePromise;

self.addEventListener('message', async ({ data }) => {
    const { id, source, filename, crossCheck } = data;
    try {
        modulePromise ??= createVerifier({
            locateFile: name => new URL(name, import.meta.url).href,
        });
        const verifier = await modulePromise;
        self.postMessage({ id, phase: 'checking' });
        const started = performance.now();
        const result = verifier.verify(source, filename, crossCheck);
        self.postMessage({ id, phase: 'done', result, elapsed: performance.now() - started });
    } catch (error) {
        modulePromise = undefined;
        self.postMessage({ id, phase: 'done', result: {
            error: { stage: 'WebAssembly', message: error instanceof Error ? error.message : String(error) },
        } });
    }
});

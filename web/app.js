const $ = id => document.getElementById(id);
const source = $('source');
const sample = $('sample');
const runButton = $('run');
const ka = {
    Main: 'Контракт функции',
    LoopPreservation: 'Сохранение инварианта',
    LoopExit: 'Выход из цикла',
    LoopConditionSafety: 'Определённость условия цикла',
    PreconditionSafety: 'Определённость предусловия',
};
const highlights = /\/\/[^\n]*|\b(?:function|requires|ensures|var|return|if|else|while|invariant|assert|assume|forall|result)\b|\b(?:int|rat|poly|abs|num|den|zero_poly|size|coeff|set_coeff|div)\b|\b(?:true|false|[0-9]+)\b/g;
const keywords = /^(function|requires|ensures|var|return|if|else|while|invariant|assert|assume|forall|result)$/;

let worker;
let serial = 0;
let pending;
let loadTicket = 0;
let filename = sample.value;
let currentReport;
let markedLine;

function element(tag, content, className) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (content !== undefined) node.textContent = content;
    return node;
}

function syncScroll() {
    $('gutter').scrollTop = source.scrollTop;
    $('highlight').scrollTop = source.scrollTop;
    $('highlight').scrollLeft = source.scrollLeft;
}

function drawEditor() {
    const lines = source.value.split('\n');
    const gutter = document.createDocumentFragment();
    const code = document.createDocumentFragment();
    for (const [index, line] of lines.entries()) {
        const marked = index + 1 === markedLine;
        gutter.append(element('span', index + 1, marked ? 'code-line marked' : 'code-line'));
        const row = element('span', undefined, marked ? 'code-line marked' : 'code-line');
        let offset = 0;
        for (const token of line.matchAll(highlights)) {
            const value = token[0];
            row.append(line.slice(offset, token.index));
            const style = value.startsWith('//') ? 'comment'
                : keywords.test(value) ? 'keyword'
                : /^(true|false|[0-9]+)$/.test(value) ? 'literal' : 'type';
            row.append(element('span', value, style));
            offset = token.index + value.length;
        }
        row.append(line.slice(offset) || (line ? '' : ' '));
        code.append(row);
    }
    $('gutter').replaceChildren(gutter);
    $('highlight').replaceChildren(code);
    syncScroll();
}

function updateCursor() {
    const lines = source.value.slice(0, source.selectionStart).split('\n');
    $('cursor').textContent = `Строка ${lines.length}, столбец ${lines.at(-1).length + 1}`;
}

function jumpToLine(line) {
    const lines = source.value.split('\n');
    if (!line || line > lines.length) return;
    const start = lines.slice(0, line - 1).reduce((sum, row) => sum + row.length + 1, 0);
    source.focus({preventScroll: true});
    source.setSelectionRange(start, start + lines[line - 1].length);
    source.scrollTop = Math.max(0, (line - 2) * Number.parseFloat(getComputedStyle(source).lineHeight));
    source.scrollIntoView({block: 'nearest'});
    updateCursor();
}

function summary(state, title, note = '', tag = '') {
    $('summary').dataset.state = state;
    $('status-icon').textContent = { proved: '✓', failed: '!', error: '!', unknown: '?' }[state] || '·';
    $('verdict-title').textContent = title;
    $('verdict-note').textContent = note;
    $('verdict-tag').textContent = tag;
    $('verdict-tag').hidden = !tag;
}

function resetResults(title = 'Готово к проверке') {
    currentReport = undefined;
    markedLine = undefined;
    $('elapsed').textContent = '';
    for (const id of ['model', 'conditions', 'diagnostic', 'warnings', 'download-report']) $(id).hidden = true;
    summary('idle', title);
    drawEditor();
}

function setSource(text, name) {
    source.value = text.replaceAll('\r\n', '\n');
    source.scrollTop = 0;
    source.scrollLeft = 0;
    filename = name;
    $('filename').textContent = filename;
    resetResults();
    updateCursor();
}

function renderModel(condition, moveCursor = false) {
    markedLine = condition.line;
    drawEditor();
    $('model').hidden = false;
    $('model-condition').textContent = `Условие №${condition.id} · ${ka[condition.kind] || condition.kind} · строка ${condition.line}`;
    const panel = $('model-values');
    panel.replaceChildren();
    if (condition.values?.length) {
        const table = element('table');
        const header = table.createTHead().insertRow();
        header.append(element('th', 'Переменная'), element('th', 'Значение'));
        const body = table.createTBody();
        for (const { name, type, value } of condition.values) {
            const row = body.insertRow();
            const label = element('td', name);
            label.append(element('small', type));
            row.append(label, element('td', value));
        }
        panel.append(table);
    } else if (!condition.notes?.length) {
        panel.append(element('p', 'В модели нет определённых свободных переменных.'));
    }
    for (const note of condition.notes || []) panel.append(element('p', note));
    $('formula-panel').hidden = !condition.formula;
    $('formula-panel').open = false;
    $('formula').textContent = condition.formula || '';
    for (const button of $('condition-list').querySelectorAll('button')) {
        button.setAttribute('aria-current', String(Number(button.dataset.vc) === condition.id));
    }
    if (moveCursor) jumpToLine(condition.line);
}

function renderError(error) {
    summary('error', error.stage || 'Ошибка проверки', 'Проверьте исходник или повторите запуск.');
    $('diagnostic').hidden = false;
    $('diagnostic-text').textContent = error.message;
    $('diagnostic-link').hidden = !error.line;
    $('diagnostic-link').onclick = () => jumpToLine(error.line);
    markedLine = error.line;
    drawEditor();
}

function renderResult(result, elapsed) {
    if (result.error) { renderError(result.error); return; }
    $('elapsed').textContent = elapsed < 1000 ? `${Math.round(elapsed)} мс` : `${(elapsed / 1000).toFixed(1)} с`;
    const conditions = result.conditions;
    const failures = conditions.filter(vc => vc.status === 'SAT');
    const unknown = conditions.filter(vc => vc.status === 'UNKNOWN');
    const passed = conditions.length - failures.length - unknown.length;
    const descriptions = {
        PROVED: ['Все условия доказаны', `Доказано ${passed} из ${conditions.length}.`],
        FAILED: ['Найден контрпример', 'Есть состояние, которое нарушает условие корректности.'],
        UNKNOWN: ['Проверка не завершена', `Z3 оставил без ответа ${unknown.length} из ${conditions.length} условий.`],
    };
    summary(result.verdict.toLowerCase(), ...descriptions[result.verdict], result.verdict);
    $('conditions').hidden = false;
    $('condition-count').textContent = `Доказано ${passed} из ${conditions.length}`;
    const list = $('condition-list');
    list.replaceChildren();
    for (const vc of conditions) {
        const li = element('li');
        const button = element('button', undefined, 'condition');
        button.type = 'button';
        button.dataset.vc = vc.id;
        const info = element('span', ka[vc.kind] || vc.kind);
        info.append(element('small', `Строка ${vc.line} · столбец ${vc.column}`));
        if (vc.reason) info.append(element('small', vc.reason));
        if (vc.crossCheck) {
            const { dpll, z3, reason } = vc.crossCheck;
            info.append(element('small', dpll ? `DPLL ${dpll} · Z3 ${z3}` : reason));
        }
        const badge = element('span', vc.status, 'condition-status');
        badge.dataset.status = vc.status;
        button.append(element('span', `#${vc.id}`, 'condition-id'), info, badge);
        button.addEventListener('click', () => {
            if (vc.status === 'SAT') renderModel(vc, true);
            else { markedLine = vc.line; drawEditor(); jumpToLine(vc.line); }
        });
        li.append(button);
        list.append(li);
    }
    if (failures.length) renderModel(failures[0]);
    if (result.report) {
        currentReport = { text: result.report, name: result.reportName };
        $('download-report').hidden = false;
    }
    $('warnings').replaceChildren(...(result.warnings || []).map(warning => element('li', warning)));
    $('warnings').hidden = !result.warnings?.length;
}

function complete() {
    pending = undefined;
    runButton.textContent = 'Проверить';
    $('results').removeAttribute('aria-busy');
}

function interrupt() {
    if (!pending) return;
    worker.terminate();
    worker = undefined;
    complete();
}

function ensureWorker() {
    if (worker) return worker;
    const instance = new Worker(new URL('./worker.js', import.meta.url), { type: 'module' });
    instance.addEventListener('message', ({ data }) => {
        if (worker !== instance || pending !== data.id) return;
        if (data.phase === 'checking') { summary('idle', 'Z3 проверяет условия…'); return; }
        complete();
        renderResult(data.result, data.elapsed);
    });
    instance.addEventListener('error', event => {
        if (worker !== instance) return;
        instance.terminate();
        worker = undefined;
        complete();
        renderError({ stage: 'Ошибка запуска WebAssembly', message: event.message || 'Проверьте доступность страницы и повторите запуск.' });
    });
    worker = instance;
    return worker;
}

function startCheck() {
    resetResults('Запускаем проверку…');
    const instance = ensureWorker();
    pending = ++serial;
    runButton.textContent = 'Остановить';
    $('results').setAttribute('aria-busy', 'true');
    instance.postMessage({ id: pending, source: source.value, filename, crossCheck: $('cross-check').checked });
}

async function loadSample() {
    const file = sample.value;
    const ticket = ++loadTicket;
    interrupt();
    if (!file) {
        runButton.disabled = false;
        return;
    }
    runButton.disabled = true;
    resetResults('Загружаем пример…');
    try {
        const response = await fetch(new URL(`./samples/${encodeURIComponent(file)}`, import.meta.url));
        if (!response.ok) throw new Error(`Не удалось загрузить ${file}`);
        const text = await response.text();
        if (ticket !== loadTicket) return;
        setSource(text, file);
        startCheck();
    } catch (error) {
        if (ticket === loadTicket) renderError({ stage: 'Загрузка примера', message: error.message });
    } finally {
        if (ticket === loadTicket) runButton.disabled = false;
    }
}

function toggleCheck() {
    if (pending) { interrupt(); resetResults('Проверка остановлена'); }
    else startCheck();
}

sample.addEventListener('change', loadSample);
runButton.addEventListener('click', toggleCheck);
$('open-file').addEventListener('click', () => $('file-picker').click());
$('file-picker').addEventListener('change', async ({ target }) => {
    const file = target.files[0];
    target.value = '';
    if (!file) return;
    const ticket = ++loadTicket;
    interrupt();
    runButton.disabled = true;
    resetResults('Читаем файл…');
    try {
        const text = await file.text();
        if (ticket !== loadTicket) return;
        sample.value = '';
        setSource(text, file.name);
    } catch (error) {
        if (ticket === loadTicket) renderError({ stage: 'Чтение файла', message: error.message });
    } finally {
        if (ticket === loadTicket) runButton.disabled = false;
    }
});
$('download-report').addEventListener('click', () => {
    if (!currentReport) return;
    const link = element('a');
    link.href = URL.createObjectURL(new Blob([currentReport.text], { type: 'text/plain;charset=utf-8' }));
    link.download = currentReport.name;
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 1000);
});
source.addEventListener('input', () => {
    ++loadTicket;
    runButton.disabled = false;
    interrupt();
    sample.value = '';
    resetResults();
    updateCursor();
});
source.addEventListener('scroll', syncScroll);
source.addEventListener('click', updateCursor);
source.addEventListener('keyup', updateCursor);
source.addEventListener('keydown', event => {
    if ((event.ctrlKey || event.metaKey) && event.key === 'Enter') {
        event.preventDefault();
        if (!runButton.disabled) toggleCheck();
    }
});

loadSample();

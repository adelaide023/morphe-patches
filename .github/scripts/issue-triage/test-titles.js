const assert = require('node:assert/strict');
const test = require('node:test');
const run = require('./triage');
const {loadApps, titleParts, validTitle} = require('./titles');

const apps = loadApps();
function issue(title, label, body) {
  return {number: 7, title, labels: [{name: label}], body, state: 'open', user: {login: 'reporter'}};
}

test('resolve app names and scoped titles from current and historical forms', () => {
  const cases = [
    ['[Feature]: Slow streaming', 'enhancement', '### App\ncandy crush saga', 'feat(Candy Crush Saga): Slow streaming'],
    ['bug(App): Premium playback stops', 'bug', '### App and version\nCandy Crush Saga (another version, type it below)', 'bug(Candy Crush Saga): Premium playback stops'],
    ['[Feature]: Add folders', 'feature', '### App\ncom.king.candycrushsaga', 'feat(Candy Crush Saga): Add folders'],
    ['[App Update]: Candy Crush Saga 1.342.2.4', 'app-update', '', 'update(Candy Crush Saga): Support 1.342.2.4'],
    ['update(Candy Crush Saga): Support 1.341.2.1', 'app-update', '### App\nCandy Crush Saga\n### New version\n1.340.0.1', 'update(Candy Crush Saga): Support 1.341.2.1'],
    ['feat(App): Mirror releases', 'feature', '### App\nAll apps', 'feat(Bundle): Mirror releases'],
    ['[App Update]:', 'app-update', '### App\nSome Other App\n### APK source\nhttps://play.google.com/store/apps/details?id=com.king.candycrushsaga\n### New version\n1.342.2.4', 'update(Candy Crush Saga): Support 1.342.2.4'],
  ];
  for (const [oldTitle, label, body, expected] of cases) {
    const report = issue(oldTitle, label, body);
    assert.equal(titleParts(report, run.parseForm(body), apps), expected);
    assert.ok(validTitle(expected));
    assert.equal(titleParts({...report, title: expected}, run.parseForm(body), apps), expected);
  }
  assert.ok(!validTitle('bug(App): Missing scope'));
  assert.ok(!validTitle('bug: Missing scope'));
  assert.equal(run.validateTitle('bug(Candy Crush Saga): Ask @maintainer', 'bug'), null);
});

test('format a flagged issue even when the model recommends closing it', async () => {
  const report = issue('[Feature]: video is stuck', 'feature', '### App\nCandy Crush Saga');
  report.labels.push({name: 'needs info'});
  const updates = [];
  const github = {rest: {issues: {
    get: async () => ({data: report}),
    update: async args => updates.push(args),
  }}};
  const context = {repo: {owner: 'example', repo: 'patches'}, eventName: 'issues', payload: {issue: report, action: 'opened'}};
  const core = {info() {}, warning() {}};
  const fetchImpl = async () => ({ok: true, text: async () => JSON.stringify({choices: [{message: {content: JSON.stringify({
    type: 'feature', close: true, title: 'feat(Candy Crush Saga): Video stalls during premium streaming',
  })}}]})});
  process.env.OPENROUTER_API_KEY = 'test';
  await run({github, context, core, fetchImpl, formatIssue: true});
  assert.deepEqual(updates, [{owner: 'example', repo: 'patches', issue_number: 7, title: 'feat(Candy Crush Saga): Video stalls during premium streaming'}]);
  delete process.env.OPENROUTER_API_KEY;
});

test('preserve a maintainer title edit when the event repeats the original body', async () => {
  const report = issue('bug(Candy Crush Saga): Patching fails', 'bug', '### App and version\nCandy Crush Saga 1.341.2.1');
  report.state = 'closed';
  report.state_reason = 'not_planned';
  const payload = {issue: report, sender: {login: 'owner'}, action: 'edited',
    changes: {title: {from: '[Bug]: Candy Crush Saga'}, body: {from: report.body}}};
  const github = {rest: {issues: {get: async () => ({data: report})}}};
  await run({github, context: {repo: {owner: 'owner', repo: 'patches'}, payload}, formatIssue: true});
});

test('apply reviewed titles once and preserve concurrent edits', () => {
  const {applyPlan} = require('./backfill');
  const repo = 'example/patches';
  const plan = {repo, issues: [{number: 7, before: '[Bug]: Playback stops',
    after: 'bug(Candy Crush Saga): Playback stops', updatedAt: '2026-11-26T13:00:00Z'}]};
  const item = {title: plan.issues[0].before, updated_at: plan.issues[0].updatedAt};
  const writes = [];
  function request(command, endpoint, ...args) {
    assert.equal(command, 'api');
    assert.equal(endpoint, 'repos/example/patches/issues/7');
    if (!args.length) return JSON.stringify(item);
    assert.deepEqual(args, ['--method', 'PATCH', '-f', 'title=bug(Candy Crush Saga): Playback stops', '--silent']);
    item.title = args[3].slice(6);
    writes.push(item.title);
  }
  const apply = () => applyPlan(plan, repo, request, () => {});
  apply();
  apply();
  item.title = 'Newer title';
  assert.throws(apply, /changed since preview/);
  plan.issues.push({...plan.issues[0], number: 8, after: null});
  assert.throws(apply, /Review the title for #8/);
  assert.deepEqual(writes, ['bug(Candy Crush Saga): Playback stops']);
});

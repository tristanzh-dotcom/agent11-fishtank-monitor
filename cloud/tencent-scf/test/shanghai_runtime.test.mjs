import assert from 'node:assert/strict';
import { createHash, createHmac } from 'node:crypto';
import test from 'node:test';

import { dispatchScfEvent } from '../src/scf_runtime.mjs';

const BEIJING_SECRET = 'synthetic-beijing-device-secret';
const SHANGHAI_SECRET = 'synthetic-shanghai-device-secret';
const BEIJING_TOKEN = 'synthetic-beijing-read-token-000000';
const SHANGHAI_TOKEN = 'synthetic-shanghai-read-token-00000';
const SHANGHAI_PATH = '/api/v1/devices/esp-sh1/temperature-summary';
const BEIJING_PATH = '/api/v1/devices/esp1/temperature-summary';
const LEGACY_PATH = '/api/v1/devices/tank01/temperature-summary';
const env = {
  COS_BUCKET: 'fishtank-monitor-1454792551',
  COS_REGION: 'ap-shanghai',
  DEVICE_SECRETS_JSON: JSON.stringify({ esp1: BEIJING_SECRET }),
  DEVICE_IDS: 'esp1',
  STATE_READ_TOKEN: BEIJING_TOKEN,
  BARK_KEY: 'synthetic-beijing-bark',
  SHANGHAI_DEVICE_SECRET: SHANGHAI_SECRET,
  SHANGHAI_STATE_READ_TOKEN: SHANGHAI_TOKEN,
  SHANGHAI_BARK_KEY: 'synthetic-shanghai-bark',
  TENCENTCLOUD_SECRETID: 'synthetic-role-id',
  TENCENTCLOUD_SECRETKEY: 'synthetic-role-key',
  TENCENTCLOUD_SESSIONTOKEN: 'synthetic-role-token',
};

function heartbeat(deviceId, secret, changes = {}, path = '/') {
  const payload = {
    device_id: deviceId,
    sent_at_ms: Date.now(),
    nonce: '0123456789abcdef',
    main_c: 25.0,
    sump_c: deviceId === 'esp-sh1' ? null : 25.1,
    uptime_ms: 10_000,
    active_events: [],
    temperature_snapshot: {
      sampled_at_ms: Date.now(),
      summary_text: deviceId === 'esp-sh1' ? '上海南美缸：25.0°C' : '北京温度摘要',
    },
    ...changes,
  };
  const body = JSON.stringify(payload);
  const hash = createHash('sha256').update(body).digest('hex');
  const signature = createHmac('sha256', secret)
    .update(`v1\n${payload.sent_at_ms}\n${payload.nonce}\n${hash}`).digest('hex');
  return {
    requestContext: { http: { method: 'POST', path } },
    rawPath: path,
    headers: { 'content-type': 'application/json', 'x-aquarium-signature': signature },
    body,
  };
}

function read(path, token, method = 'GET') {
  return {
    requestContext: { http: { method, path } },
    rawPath: path,
    headers: token === null ? {} : { authorization: `Bearer ${token}` },
  };
}

function harness(initial = {}, { failedRead, failedWrite, failedBark } = {}) {
  const objects = new Map(Object.entries(initial));
  const reads = [];
  const writes = [];
  const notifications = [];
  class LocalCos {
    getObject(params, done) {
      reads.push(params.Key);
      if (params.Key === failedRead) return done(new Error('synthetic read failure'));
      if (!objects.has(params.Key)) return done({ code: 'NoSuchKey' });
      return done(null, { Body: Buffer.from(JSON.stringify(objects.get(params.Key))) });
    }
    putObject(params, done) {
      writes.push(params.Key);
      if (params.Key === failedWrite) return done(new Error('synthetic write failure'));
      objects.set(params.Key, JSON.parse(params.Body));
      return done(null, {});
    }
  }
  return {
    objects, reads, writes, notifications,
    async dispatch(event, configuration = env) {
      return dispatchScfEvent(event, {}, configuration, {
        CosCtor: LocalCos,
        minimumHeartbeatDurationMs: 0,
        fetchImpl: async (url, options) => {
          assert.equal(url, 'https://api.day.app/push');
          const message = JSON.parse(options.body);
          notifications.push(message);
          return { ok: message.device_key !== failedBark, status: 503 };
        },
      });
    },
  };
}

function stored(deviceId, changes = {}) {
  return {
    schemaVersion: 2,
    deviceId,
    lastSeenAtMs: Date.now() - 1_000,
    mainC: 25.0,
    sumpC: deviceId === 'esp-sh1' ? null : 25.1,
    connectivityStatus: 'online',
    activeEvents: [],
    temperatureSnapshot: { sampledAtMs: Date.now() - 1_000, summaryText: deviceId },
    ...changes,
  };
}

test('accepts independent uploads and summaries while keeping the Beijing alias on Beijing COS', async () => {
  const h = harness();
  for (const [id, secret] of [['esp1', BEIJING_SECRET], ['esp-sh1', SHANGHAI_SECRET]]) {
    const response = await h.dispatch(heartbeat(id, secret));
    assert.equal(response.statusCode, 200, id);
    assert.equal(JSON.parse(response.body).device_id, id);
  }
  assert.deepEqual(h.writes, ['devices/esp1/state.json', 'devices/esp-sh1/state.json']);
  assert.equal(h.objects.get('devices/esp-sh1/state.json').sumpC, null);
  for (const [path, token, expected] of [
    [BEIJING_PATH, BEIJING_TOKEN, '北京温度摘要'],
    [LEGACY_PATH, BEIJING_TOKEN, '北京温度摘要'],
    [SHANGHAI_PATH, SHANGHAI_TOKEN, '上海南美缸：25.0°C'],
  ]) {
    const response = await h.dispatch(read(path, token));
    assert.equal(response.statusCode, 200, path);
    assert.equal(response.body, expected);
    assert.equal(response.headers['cache-control'], 'no-store');
    assert.equal(response.headers['content-type'], 'text/plain; charset=utf-8');
  }
  assert.deepEqual(h.reads.slice(2), [
    'devices/esp1/state.json', 'devices/esp1/state.json', 'devices/esp-sh1/state.json',
  ]);
  assert.deepEqual(h.notifications, []);
});

test('rejects cross-device signatures, scoped tokens, missing authorization and unknown upload identity', async () => {
  const h = harness();
  for (const event of [
    heartbeat('esp-sh1', BEIJING_SECRET),
    heartbeat('esp1', SHANGHAI_SECRET),
    heartbeat('unknown-device', SHANGHAI_SECRET),
    read(SHANGHAI_PATH, BEIJING_TOKEN),
    read(BEIJING_PATH, SHANGHAI_TOKEN),
    read(LEGACY_PATH, SHANGHAI_TOKEN),
    read(SHANGHAI_PATH, null),
  ]) {
    assert.equal((await h.dispatch(event)).statusCode, 401);
  }
  assert.deepEqual(h.reads, []);
  assert.deepEqual(h.writes, []);
  assert.deepEqual(h.notifications, []);
});

test('rejects writes through summary/state/unknown paths and wrong HTTP methods', async () => {
  const h = harness();
  for (const [path, method, expected] of [
    [SHANGHAI_PATH, 'POST', 405],
    [SHANGHAI_PATH, 'PUT', 405],
    [SHANGHAI_PATH, 'HEAD', 405],
    [BEIJING_PATH, 'POST', 405],
    [LEGACY_PATH, 'POST', 405],
    ['/api/v1/devices/esp1/state', 'POST', 405],
    ['/api/v1/devices/tank01/state', 'POST', 405],
    ['/api/v1/devices/esp-sh1/state', 'GET', 400],
    ['/api/v1/devices/esp-sh1/state', 'POST', 400],
    ['/unrecognized', 'POST', 400],
    ['/', 'PUT', 405],
  ]) {
    const event = heartbeat('esp-sh1', SHANGHAI_SECRET, {}, path);
    event.requestContext.http.method = method;
    assert.equal((await h.dispatch(event)).statusCode, expected, `${method} ${path}`);
  }
  assert.deepEqual(h.reads, []);
  assert.deepEqual(h.writes, []);
});

test('missing or invalid Shanghai configuration closes Shanghai while Beijing upload/read/Timer works', async () => {
  for (const changes of [
    { SHANGHAI_DEVICE_SECRET: undefined, SHANGHAI_STATE_READ_TOKEN: undefined, SHANGHAI_BARK_KEY: undefined },
    { SHANGHAI_DEVICE_SECRET: 'short' },
    { SHANGHAI_STATE_READ_TOKEN: 'short' },
    { SHANGHAI_BARK_KEY: '' },
    { SHANGHAI_STATE_READ_TOKEN: BEIJING_TOKEN },
    { SHANGHAI_DEVICE_SECRET: BEIJING_SECRET },
  ]) {
    const h = harness();
    const configuration = { ...env, ...changes };
    assert.equal((await h.dispatch(heartbeat('esp1', BEIJING_SECRET), configuration)).statusCode, 200);
    assert.equal((await h.dispatch(read(LEGACY_PATH, BEIJING_TOKEN), configuration)).statusCode, 200);
    const shRead = await h.dispatch(read(SHANGHAI_PATH, SHANGHAI_TOKEN), configuration);
    assert.equal(shRead.statusCode, 503);
    assert.equal(shRead.body, '温度数据暂不可用。');
    assert.equal((await h.dispatch(heartbeat('esp-sh1', SHANGHAI_SECRET), configuration)).statusCode, 401);
    const timer = await h.dispatch({ Type: 'Timer' }, configuration);
    assert.equal(timer.transitioned, 0);
    assert.equal(h.reads.includes('devices/esp-sh1/state.json'), false);
    assert.equal(h.writes.includes('devices/esp-sh1/state.json'), false);
  }
});

test('temporary shared Bark recipient keeps Shanghai upload and query authorization isolated', async () => {
  const h = harness();
  const configuration = { ...env, SHANGHAI_BARK_KEY: env.BARK_KEY };
  assert.equal((await h.dispatch(heartbeat('esp-sh1', SHANGHAI_SECRET), configuration)).statusCode, 200);
  assert.equal((await h.dispatch(read(SHANGHAI_PATH, SHANGHAI_TOKEN), configuration)).statusCode, 200);
  assert.equal((await h.dispatch(read(SHANGHAI_PATH, BEIJING_TOKEN), configuration)).statusCode, 401);
  assert.equal((await h.dispatch(read(BEIJING_PATH, SHANGHAI_TOKEN), configuration)).statusCode, 401);
});

test('uses independent names and recipients for each offline and recovery transition only', async () => {
  const h = harness({
    'devices/esp1/state.json': stored('esp1', { lastSeenAtMs: Date.now() - 1_000_000 }),
    'devices/esp-sh1/state.json': stored('esp-sh1', { lastSeenAtMs: Date.now() - 1_000_000 }),
  });
  assert.deepEqual(await h.dispatch({ Type: 'Timer' }), { checked: 2, transitioned: 2, failed: 0 });
  assert.deepEqual(await h.dispatch({ Type: 'Timer' }), { checked: 2, transitioned: 0, failed: 0 });
  assert.equal((await h.dispatch(heartbeat('esp1', BEIJING_SECRET))).statusCode, 200);
  assert.equal((await h.dispatch(heartbeat('esp-sh1', SHANGHAI_SECRET))).statusCode, 200);
  assert.deepEqual(await h.dispatch({ Type: 'Timer' }), { checked: 2, transitioned: 2, failed: 0 });
  assert.deepEqual(await h.dispatch({ Type: 'Timer' }), { checked: 2, transitioned: 0, failed: 0 });
  assert.deepEqual(h.notifications.map((n) => [n.device_key, n.title]), [
    ['synthetic-beijing-bark', '【注意·首次】鱼缸监控｜温控ESP1号连接中断'],
    ['synthetic-shanghai-bark', '【注意·首次】鱼缸监控｜上海南美缸连接中断'],
    ['synthetic-beijing-bark', '【信息·恢复】鱼缸监控｜温控ESP1号连接已恢复'],
    ['synthetic-shanghai-bark', '【信息·恢复】鱼缸监控｜上海南美缸连接已恢复'],
  ]);
  assert.match(h.notifications[1].body, /设备：上海南美缸（云端监测）/);
  assert.match(h.notifications[3].body, /设备：上海南美缸（云端监测）/);
});

test('a single-device COS or Bark failure still processes the other device', async () => {
  for (const faults of [
    { failedRead: 'devices/esp1/state.json' },
    { failedWrite: 'devices/esp1/state.json' },
    { failedBark: 'synthetic-beijing-bark' },
    { failedRead: 'devices/esp-sh1/state.json' },
    { failedWrite: 'devices/esp-sh1/state.json' },
    { failedBark: 'synthetic-shanghai-bark' },
  ]) {
    const h = harness({
      'devices/esp1/state.json': stored('esp1', { lastSeenAtMs: Date.now() - 1_000_000 }),
      'devices/esp-sh1/state.json': stored('esp-sh1', { lastSeenAtMs: Date.now() - 1_000_000 }),
    }, faults);
    assert.deepEqual(await h.dispatch({ Type: 'Timer' }), { checked: 2, transitioned: 1, failed: 1 });
  }
});

test('keeps the existing 768-byte UTF-8 summary and 2048-byte heartbeat limits for Shanghai', async () => {
  const h = harness();
  const snapshot = (text) => ({ sampled_at_ms: Date.now(), summary_text: text });
  assert.equal((await h.dispatch(heartbeat('esp-sh1', SHANGHAI_SECRET, {
    temperature_snapshot: snapshot('温'.repeat(256)),
  }))).statusCode, 200);
  assert.equal((await h.dispatch(read(SHANGHAI_PATH, SHANGHAI_TOKEN))).body, '温'.repeat(256));
  assert.equal((await h.dispatch(heartbeat('esp-sh1', SHANGHAI_SECRET, {
    temperature_snapshot: snapshot('温'.repeat(256) + 'a'),
  }))).statusCode, 400);
  const boundary = heartbeat('esp-sh1', SHANGHAI_SECRET, { padding: '' });
  const remaining = 2048 - Buffer.byteLength(boundary.body);
  assert.equal((await h.dispatch(heartbeat('esp-sh1', SHANGHAI_SECRET, {
    nonce: 'abcdef0123456789', padding: 'a'.repeat(remaining),
  }))).statusCode, 200);
  assert.equal((await h.dispatch(heartbeat('esp-sh1', SHANGHAI_SECRET, {
    padding: 'a'.repeat(remaining + 1),
  }))).statusCode, 413);
});

test('refuses a mismatched COS device identity and suppresses stale, offline and missing Shanghai summaries', async () => {
  for (const [state, expectedStatus, expectedBody] of [
    [stored('esp1'), 503, '温度数据暂不可用。'],
    [stored('esp-sh1', { connectivityStatus: 'offline' }), 200, '设备已离线，温度信息暂不可用。'],
    [stored('esp-sh1', { temperatureSnapshot: undefined }), 200, '暂无温度数据，请稍后重试。'],
  ]) {
    const h = harness({ 'devices/esp-sh1/state.json': state });
    const response = await h.dispatch(read(SHANGHAI_PATH, SHANGHAI_TOKEN));
    assert.equal(response.statusCode, expectedStatus);
    assert.equal(response.body, expectedBody);
    assert.deepEqual(h.writes, []);
  }
  const h = harness({ 'devices/esp-sh1/state.json': stored('esp-sh1', {
    temperatureSnapshot: { sampledAtMs: Date.now() - 601_000, summaryText: '旧温度 25.0°C' },
  }) });
  const response = await h.dispatch(read(SHANGHAI_PATH, SHANGHAI_TOKEN));
  assert.equal(response.statusCode, 200);
  assert.match(response.body, /^温度数据暂未更新，最后采样时间：/);
  assert.equal(response.body.includes('25.0°C'), false);
});
